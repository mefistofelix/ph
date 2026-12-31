// The libraries in Rust that stdlibx.c uses, in one archive with one runtime. Turso has its own functions for C, the others have them here.
extern crate turso_sdk_kit;
pub use libz_rs_sys; // zlib, for everything that is in C
use jsonata_rs::{Context, Error, Expression, FunctionContext, ValueRef};
use serde_json::Value as Json;
use std::{cell::RefCell, collections::HashMap, ffi::{c_char, c_void}, rc::Rc, slice, str};

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Text { s: *const u8, len: usize }
impl From<&str> for Text { fn from(t: &str) -> Text { Text { s: t.as_ptr(), len: t.len() } } }
impl Text {
    unsafe fn get<'a>(self) -> Result<&'a str, Error> { str::from_utf8(unsafe { slice::from_raw_parts(self.s, self.len) }).map_err(|_| Error::InvalidJson("it is not UTF-8".into())) }
}

// ---- JSONata: everything goes and comes as JSON, that the library reads by itself, only the parts it needs
#[repr(C)]
pub struct Bind { name: Text, json: Text, takes: i32 } // takes: arguments of a function, or -1
#[derive(Clone, Copy)]
struct Ph(unsafe extern "C" fn(*mut c_void, i32, Text) -> Text, *mut c_void); // calls the function of that number, with the array of its arguments; or gives the end: -1 the result, -2 nothing, -3 an error
unsafe impl Send for Ph {} // the library asks for it, but calls from the thread that called it
unsafe impl Sync for Ph {}
fn value<'a>(c: &FunctionContext<'a, '_>, j: Json) -> ValueRef<'a> {
    match j {
        Json::Null => c.null(),
        Json::Bool(b) => c.bool(b),
        Json::Number(n) => c.number(n.as_f64().unwrap_or(0.0)),
        Json::String(s) => c.string(&s),
        Json::Array(a) => c.array(a.into_iter().map(|x| value(c, x))),
        Json::Object(o) => { let o: Vec<_> = o.into_iter().map(|(k, x)| (k, value(c, x))).collect(); c.object(o.iter().map(|(k, x)| (k.as_str(), *x))) }
    }
}
impl Ph { fn call(self, what: i32, t: &str) -> Text { unsafe { self.0(self.1, what, t.into()) } } }

thread_local! { static READY: RefCell<HashMap<String, Rc<Expression>>> = RefCell::default(); }

unsafe fn jsonata(e: Text, data: Text, bind: &[Bind], ph: Ph) -> Result<Option<String>, Error> { unsafe {
    let text = e.get()?;
    let known = READY.with_borrow(|r| r.get(text).cloned());
    let e = match known {
        Some(e) => e,
        None => {
            let new = Rc::new(Expression::parse(text)?);
            READY.with_borrow_mut(|r| { if r.len() > 255 { r.clear() } r.insert(text.into(), new.clone()) });
            new
        }
    };
    let mut c = Context::new();
    for (i, b) in bind.iter().enumerate() {
        if b.takes < 0 { c.bind_json(b.name.get()?, b.json.get()?)?; continue }
        c.register_function(b.name.get()?, b.takes as usize, move |c, v| {
            let args = c.array(v.iter().copied()).to_json().unwrap_or_default();
            let t = ph.call(i as i32, &args);
            if t.s.is_null() { Err(Error::D3137Error(0, String::new())) } else { serde_json::from_str(t.get()?).map(|j| value(c, j)).map_err(|e| Error::InvalidJson(e.to_string())) }
        });
    }
    if bind.is_empty() && !["function", "λ", "eval"].iter().any(|w| text.contains(w)) { return e.evaluate_json(data.get()?) } // the shortest way
    c.set_max_depth(Some(500)); // or a function that calls itself forever would end the stack. With a limit it does not make threads, either: functions of ph are called from here
    c.evaluate_json(&e, data.get()?).map(|v| v.to_json())
} }
thread_local! { static TRIED: std::cell::Cell<bool> = const { std::cell::Cell::new(false) } }
fn tried<T>(f: impl FnOnce() -> T) -> Result<T, String> { // a library that gives up is an error of who called it, not the end of the program
    static ONCE: std::sync::Once = std::sync::Once::new();
    ONCE.call_once(|| { let old = std::panic::take_hook(); std::panic::set_hook(Box::new(move |i| if !TRIED.get() { old(i) })) });
    let before = TRIED.replace(true);
    let r = std::panic::catch_unwind(std::panic::AssertUnwindSafe(f));
    TRIED.set(before);
    r.map_err(|e| format!("the library gave up: {}", e.downcast_ref::<String>().map(String::as_str).or(e.downcast_ref::<&str>().copied()).unwrap_or("?")))
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn jsonata_run(e: Text, data: Text, bind: *const Bind, n: usize, call: unsafe extern "C" fn(*mut c_void, i32, Text) -> Text, to: *mut c_void) {
    let ph = Ph(call, to);
    match tried(|| unsafe { jsonata(e, data, if n > 0 { slice::from_raw_parts(bind, n) } else { &[] }, Ph(call, to)) }.map_err(|e| e.to_string())).flatten() {
        Ok(Some(t)) => ph.call(-1, &t),
        Ok(None) => ph.call(-2, ""),
        Err(e) => ph.call(-3, &e),
    };
}

// ---- Documents: html5ever reads HTML, xot holds the tree and reads XML, selectors finds by CSS, xee by XPath. ph has nodes, that keep alive their document
use cssparser::ToCss;
use encoding_rs::{Encoding, UTF_8};
use html5ever::serialize::{Serialize, SerializeOpts, Serializer, TraversalScope, serialize};
use html5ever::{ExpandedName, LocalName, Namespace, ParseOpts, QualName, interface as html, tendril::{StrTendril, TendrilSink}};
use selectors::{OpaqueElement, attr::*, bloom::BloomFilter, context::*, matching, parser::*};
use std::{borrow::Cow, fmt, io, mem};
use xee_xpath_compiler::{atomic::Atomic, context::{DocumentsRef, StaticContextBuilder}, interpreter::Program, sequence::Item};
use xot::{NameId, Node, NodeEdge, Value as Is, ValueType as Kind, Xot, output::xml};

const GONE: &str = "the node is no more"; // only a declaration of namespace, that XPath found and saving made useless
const HTML: &str = "http://www.w3.org/1999/xhtml";
const KNOWN: [(&str, &str); 3] = [("xlink:", "http://www.w3.org/1999/xlink"), ("xml:", "http://www.w3.org/XML/1998/namespace"), ("xmlns:", "http://www.w3.org/2000/xmlns/")];
struct Doc {
    x: Xot, root: Node, html: bool, quirks: bool, pretty: bool,
    kind: Option<[String; 3]>, // <!DOCTYPE name "public" "system">, which is not in the tree
    url: String, code: &'static Encoding,
    order: Option<DocumentsRef>, // where xee keeps the order of the nodes: a new one when something moved
    held: HashMap<Node, *mut c_void>, // those that ph has, with its value: a node is always the same thing
}
type Shared = Rc<RefCell<Doc>>;
pub struct Held { d: Shared, n: Node }
struct Wrong(i64, Cow<'static, str>); // the code of a DOMException; 0: an Error, -1: a ValueError
fn wrong<T>(code: i64, t: impl Into<Cow<'static, str>>) -> Result<T, Wrong> { Err(Wrong(code, t.into())) }
impl From<xot::Error> for Wrong { fn from(e: xot::Error) -> Wrong { Wrong(11, e.to_string().into()) } }
enum Out { Nil, Bool(bool), Int(i64), Real(f64), Text(String), Raw(Vec<u8>), Node(Node), List(Vec<Out>), Map(Vec<(String, Out)>) }
impl From<bool> for Out { fn from(b: bool) -> Out { Out::Bool(b) } }
impl From<usize> for Out { fn from(n: usize) -> Out { Out::Int(n as i64) } }
impl From<&str> for Out { fn from(t: &str) -> Out { Out::Text(t.into()) } }
impl From<String> for Out { fn from(t: String) -> Out { Out::Text(t) } }
impl From<Node> for Out { fn from(n: Node) -> Out { Out::Node(n) } }
impl<T: Into<Out>> From<Option<T>> for Out { fn from(o: Option<T>) -> Out { o.map_or(Out::Nil, Into::into) } }
impl<T: Into<Out>> From<Vec<T>> for Out { fn from(l: Vec<T>) -> Out { Out::List(l.into_iter().map(Into::into).collect()) } }

fn name_ok(t: &str) -> Result<(), Wrong> {
    let first = t.chars().next().is_some_and(|c| c.is_alphabetic() || c == '_' || c == ':' || !c.is_ascii());
    if first && t.chars().all(|c| c.is_alphanumeric() || "-._:".contains(c) || !c.is_ascii()) { Ok(()) } else { wrong(5, "Invalid Character Error") }
}
fn decode<'a>(b: &'a [u8], label: &str, html: bool) -> Result<(Cow<'a, str>, &'static Encoding), Wrong> { // by what is asked, by its first bytes, or by what it says of itself
    let said = || {
        let t = String::from_utf8_lossy(&b[..b.len().min(1024)]).to_ascii_lowercase();
        let t = if html { let t = &t[t.find("<meta")?..]; &t[t.find("charset")?..] } else { let t = t.strip_prefix("<?xml")?.split("?>").next()?; &t[t.find("encoding")?..] };
        Encoding::for_label(t.split_once('=')?.1.trim_start().trim_start_matches(['"', '\'']).split(['"', '\'', ' ', ';', '>', '/']).next()?.as_bytes()).map(|e| e.output_encoding())
    };
    let e = if label.is_empty() { said().unwrap_or(UTF_8) } else if let Some(e) = Encoding::for_label(label.as_bytes()) { e } else { return wrong(-1, "(): Argument #3 ($overrideEncoding) must be a valid document encoding") };
    let (t, e, _) = e.decode(b);
    Ok((t, e))
}
fn kind_of(t: &str) -> Option<(usize, usize, [String; 3])> { // where <!DOCTYPE ...> is, which xot does not take
    let at = t.find("<!DOCTYPE")?;
    if t[..at].split('<').skip(1).any(|p| !p.starts_with(['?', '!'])) { return None }
    let (mut quote, mut deep) = (None, false);
    let end = at + t[at..].find(|c| match (quote, c) {
        (Some(q), _) => { if q == c { quote = None } false }
        (_, '"' | '\'') => { quote = Some(c); false }
        (_, '[' | ']') => { deep = c == '['; false }
        _ => c == '>' && !deep
    })?;
    let what = t[at + 9..end].split('[').next()?;
    let mut w = what.split_whitespace();
    let (name, public) = (w.next()?.to_string(), w.next() == Some("PUBLIC"));
    let mut q = what.split(['"', '\'']).skip(1).step_by(2).map(String::from);
    let first = if public { q.next() } else { None };
    Some((at, end + 1, [name, first.unwrap_or_default(), q.next().unwrap_or_default()]))
}

impl Doc {
    fn new(html: bool) -> Doc {
        let mut x = Xot::new();
        x.set_text_consolidation(false);
        let root = x.new_document();
        Doc { x, root, html, quirks: false, pretty: false, kind: None, url: "about:blank".into(), code: UTF_8, order: None, held: HashMap::new() }
    }
    fn read(&mut self, t: &str) -> Result<(), Wrong> {
        if self.html { self.html_in(t, None); return Ok(()) }
        let cut = kind_of(t);
        let all = match &cut { Some((from, to, _)) => Cow::Owned([&t[..*from], &t[*to..]].concat()), None => t.into() };
        self.root = self.x.parse(&all).map_err(|e| Wrong(12, format!("XML fragment is not well-formed: {e}").into()))?;
        self.kind = cut.map(|c| c.2);
        Ok(())
    }
    // -- names
    fn id(&mut self, ns: &str, local: &str) -> NameId { let s = self.x.add_namespace(ns); self.x.add_name_ns(local, s) }
    fn is_html(&self, n: Node) -> bool { self.html && self.x.is_element(n) && self.x.uri_str(self.x.get_element_name(n)) == HTML }
    fn whole(&self, e: Node, id: NameId) -> Cow<'_, str> { // with its prefix
        let (local, ns) = self.x.name_ns_str(id);
        if ns.is_empty() || (self.html && ns == HTML) { return local.into() }
        if let Some(k) = KNOWN.iter().find(|k| k.1 == ns) { return if local == "xmlns" { local.into() } else { [k.0, local].concat().into() } }
        self.x.full_name(e, id).map_or(local.into(), Cow::Owned)
    }
    fn whole_of(&self, n: Node) -> Cow<'_, str> { self.x.node_name(n).map_or("".into(), |id| self.whole(if self.x.is_attribute_node(n) { self.x.parent(n).unwrap_or(n) } else { n }, id)) }
    fn tag(&self, n: Node) -> String { let t = self.whole_of(n); if self.is_html(n) { t.to_ascii_uppercase() } else { t.into() } }
    fn qualified(&mut self, e: Node, ns: &str, q: &str) -> Result<NameId, Wrong> { // the name, whose prefix is declared there if it is not known
        name_ok(q)?;
        let (prefix, local) = q.split_once(':').unwrap_or(("", q));
        if !prefix.is_empty() && ns.is_empty() { return wrong(14, "Namespace Error") }
        if !self.html && !KNOWN.iter().any(|k| k.1 == ns) {
            let (p, s) = (self.x.add_prefix(prefix), self.x.add_namespace(ns));
            if self.x.namespace_for_prefix(e, p) != Some(s) && !(prefix.is_empty() && ns.is_empty()) { self.x.set_namespace(e, p, s) }
        }
        Ok(self.id(ns, local))
    }
    fn element(&mut self, ns: &str, q: &str) -> Result<Node, Wrong> {
        let any = self.id("", "x");
        let e = self.x.new_element(any);
        let id = self.qualified(e, ns, q)?;
        self.x.set_element_name(e, id);
        Ok(e)
    }
    fn attr_id(&self, e: Node, q: &str) -> Option<NameId> {
        let q = if q.bytes().any(|b| b.is_ascii_uppercase()) && self.is_html(e) { Cow::Owned(q.to_ascii_lowercase()) } else { q.into() };
        if q.contains(':') { self.x.attributes(e).keys().find(|k| self.whole(e, *k) == q) } else { self.x.name(&q) }
    }
    fn attr(&self, e: Node, name: &str) -> Option<&str> { if self.x.is_element(e) { self.x.get_attribute(e, self.x.name(name)?) } else { None } }
    fn attr_set(&mut self, e: Node, name: &str, v: &str) { let id = self.id("", name); self.x.set_attribute(e, id, v) }
    fn attr_drop(&mut self, e: Node, id: Option<NameId>) {
        let Some(a) = id.and_then(|id| self.x.attributes(e).get_node(id)) else { return };
        self.out(a);
        self.loose(a)
    }
    // -- the tree
    fn moved(&mut self) -> &mut Xot { self.order = None; &mut self.x }
    fn out(&mut self, n: Node) {
        if self.x.parent(n).is_none() { return }
        if !self.html && self.x.is_element(n) { for s in self.x.unresolved_namespaces(n) { if let Some(p) = self.x.prefix_for_namespace(n, s) { self.x.set_namespace(n, p, s) } } } // the prefixes it had from above
        self.moved().detach(n).unwrap_or_default()
    }
    fn loose(&mut self, n: Node) { // a tree that is not in the document, and of which ph has nothing, ends
        if self.x.is_removed(n) { return }
        let top = self.x.root(n);
        if top != self.root && !self.x.all_descendants(top).any(|k| self.held.contains_key(&k)) { self.x.remove(top).unwrap_or_default() }
    }
    fn clear(&mut self, n: Node) { while let Some(c) = self.x.first_child(n) { self.out(c); self.loose(c) } }
    fn insert(&mut self, to: Node, n: Node, before: Option<Node>) -> Result<(), Wrong> { // a fragment gives what it has
        if !matches!(self.x.value_type(to), Kind::Element | Kind::Document) || n == self.root || self.x.is_attribute_node(n) || self.x.ancestors(to).any(|a| a == n) { return wrong(3, "Hierarchy Request Error") }
        if before.is_some_and(|b| self.x.parent(b) != Some(to)) { return wrong(8, "Not Found Error") }
        let before = if before == Some(n) { self.x.next_sibling(n) } else { before };
        let all = if self.x.is_document(n) { self.x.children(n).collect() } else { vec![n] };
        if to == self.root {
            if all.iter().any(|c| self.x.is_text(*c)) { return wrong(3, "Cannot insert text as a child of a document") }
            if all.iter().copied().chain(self.x.children(to).filter(|c| *c != n)).filter(|c| self.x.is_element(*c)).count() > 1 { return wrong(3, "Cannot have more than one element child in a document") }
        }
        for c in all {
            self.out(c);
            match before { Some(b) => self.moved().insert_before(b, c)?, None => self.moved().append(to, c)? }
        }
        Ok(())
    }
    fn text_set(&mut self, n: Node, t: &str) -> Result<(), Wrong> { // textContent, nodeValue, data
        if matches!(self.x.value_type(n), Kind::Element | Kind::Document) {
            self.clear(n);
            if !t.is_empty() { let t = self.x.new_text(t); self.insert(n, t, None)? }
            return Ok(())
        }
        match self.moved().value_mut(n) {
            Is::Text(x) => x.set(t),
            Is::Comment(x) => x.set(t)?,
            Is::ProcessingInstruction(x) => x.set_data(Some(t)),
            Is::Attribute(x) => x.set_value(t),
            _ => {}
        }
        Ok(())
    }
    fn data(&self, n: Node) -> Option<&str> {
        match self.x.value(n) { Is::Text(t) => Some(t.get()), Is::Comment(t) => Some(t.get()), Is::ProcessingInstruction(t) => Some(t.data().unwrap_or("")), Is::Attribute(a) => Some(a.value()), _ => None }
    }
    fn import(&mut self, f: &Doc, n: Node) -> Node { // a copy of what is in another document
        let (mut at, mut new) = (vec![], n);
        for e in f.x.all_traverse(n) {
            let NodeEdge::Start(m) = e else { new = at.pop().unwrap_or(new); continue };
            let mut name = |id| { let (l, s) = f.x.name_ns_str(id); self.id(s, l) };
            new = match f.x.value(m) {
                Is::Document => self.x.new_document(),
                Is::Element(e) => { let id = name(e.name()); self.x.new_element(id) }
                Is::Text(t) => self.x.new_text(t.get()),
                Is::Comment(t) => self.x.new_comment(t.get()),
                Is::ProcessingInstruction(p) => { let id = name(p.target()); self.x.new_processing_instruction(id, p.data()) }
                Is::Attribute(a) => { let id = name(a.name()); self.x.new_attribute_node(id, a.value().into()) }
                Is::Namespace(s) => { let (p, s) = (self.x.add_prefix(f.x.prefix_str(s.prefix())), self.x.add_namespace(f.x.namespace_str(s.namespace()))); self.x.new_namespace_node(p, s) }
            };
            if let Some(a) = at.last() { self.x.any_append(*a, new).unwrap(); }
            at.push(new)
        }
        if !f.html && f.x.is_element(n) { for s in f.x.unresolved_namespaces(n) { if let Some(p) = f.x.prefix_for_namespace(n, s) { let (p, s) = (self.x.add_prefix(f.x.prefix_str(p)), self.x.add_namespace(f.x.namespace_str(s))); self.x.set_namespace(new, p, s) } } }
        new
    }
    fn elements(&self, n: Node, f: impl Fn(Node) -> bool) -> Out { self.x.descendants(n).skip(1).filter(|m| self.x.is_element(*m) && f(*m)).collect::<Vec<_>>().into() }
    fn near(&self, n: Option<Node>, next: fn(&Xot, Node) -> Option<Node>) -> Option<Node> { let mut n = n; while let Some(m) = n && !self.x.is_element(m) { n = next(&self.x, m) } n } // the first element from there
    fn after(x: &Xot, n: Node) -> Option<Node> { x.next_sibling(n) }
    fn before(x: &Xot, n: Node) -> Option<Node> { x.previous_sibling(n) }
    fn top(&self) -> Option<Node> { self.near(self.x.first_child(self.root), Doc::after) }
    fn part(&self, name: &str) -> Option<Node> { self.x.children(self.top()?).find(|n| self.is_html(*n) && self.whole_of(*n) == name) } // head, body
    fn title(&self) -> Option<Node> { self.x.descendants(self.root).find(|n| self.is_html(*n) && self.whole_of(*n) == "title") }
    // -- text
    fn html_out(&self, n: Node, inner: bool) -> Vec<u8> {
        let scope = if inner || self.x.is_document(n) { TraversalScope::ChildrenOnly(self.x.is_element(n).then(|| self.html_name(self.x.get_element_name(n)))) } else { TraversalScope::IncludeNode };
        let mut to = match &self.kind { Some(k) if n == self.root => format!("<!DOCTYPE {}>", k[0]).into_bytes(), _ => vec![] };
        serialize(&mut to, &Html(self, n), SerializeOpts { scripting_enabled: false, traversal_scope: scope, create_missing_parent: true }).unwrap_or_default();
        to
    }
    fn html_name(&self, id: NameId) -> QualName { let (l, s) = self.x.name_ns_str(id); QualName::new(None, Namespace::from(s), LocalName::from(l)) }
    fn xml_out(&mut self, n: Node, head: bool, pretty: bool) -> Result<String, Wrong> {
        let mut own;
        let top = self.x.root(n);
        let x = if self.html { own = self.x.clone(); &mut own } else { &mut self.x };
        if self.html { for m in x.descendants(top).filter(|m| x.is_element(*m)).collect::<Vec<_>>() { // what a page leaves unsaid
            let ns = |x: &Xot, m| x.element(m).map(|e| x.namespace_for_name(e.name()));
            let (mine, none, link) = (ns(x, m).unwrap(), x.empty_prefix(), x.add_namespace(KNOWN[0].1));
            for id in x.attributes(m).keys().collect::<Vec<_>>() {
                if x.namespace_for_name(id) == link { let p = x.add_prefix("xlink"); x.set_namespace(m, p, link) }
                if x.local_name_str(id) == "xmlns" || x.uri_str(id) == KNOWN[2].1 { x.remove_attribute(m, id) }
            }
            if x.parent(m).and_then(|p| ns(x, p)) != Some(mine) { x.set_namespace(m, none, mine) }
        } }
        if x.is_element(top) || x.first_child(top).is_some() { x.deduplicate_namespaces(top); x.create_missing_prefixes(top)? }
        let p = xml::Parameters { indentation: pretty.then(Default::default), ..Default::default() };
        let mut to = String::new();
        if head {
            to = format!("<?xml version=\"1.0\" encoding=\"{}\"{}?>\n", self.code.name(), if self.html { " standalone=\"yes\"" } else { "" });
            if let Some([name, public, system]) = &self.kind {
                to += "<!DOCTYPE "; to += name;
                if !public.is_empty() { to += &format!(" PUBLIC \"{public}\" \"{system}\"") } else if !system.is_empty() { to += &format!(" SYSTEM \"{system}\"") }
                to += ">\n"
            }
        }
        to += x.serialize_xml_string(p, n)?.trim_end_matches(if pretty { "\n" } else { "" });
        Ok(to)
    }
    fn markup(&mut self, n: Node, inner: bool) -> Result<Out, Wrong> { // innerHTML, outerHTML
        if self.html { return Ok(String::from_utf8_lossy(&self.html_out(n, inner)).into_owned().into()) }
        if !inner { return Ok(self.xml_out(n, false, false)?.into()) }
        let mut t = String::new();
        for c in self.x.children(n).collect::<Vec<_>>() { t += &self.xml_out(c, false, false)? }
        Ok(t.into())
    }
    fn html_in(&mut self, t: &str, within: Option<QualName>) -> Node { // the document, or a fragment with what goes within an element of that name
        let mut d = mem::replace(self, Doc::new(true));
        let at = if within.is_some() { d.x.new_document() } else { d.root };
        let mut how = ParseOpts::default();
        how.tree_builder.scripting_enabled = false;
        let sink = Sink { d: RefCell::new(d), at };
        let sink = match within { None => html5ever::parse_document(sink, how).one(t), Some(name) => html5ever::parse_fragment(sink, how, name, vec![], false).one(t) };
        *self = sink.d.into_inner();
        at
    }
    fn fragment(&mut self, within: Node, t: &str) -> Result<Node, Wrong> {
        let within = if self.x.is_element(within) { Some(within) } else { None };
        let (all, from) = if self.html {
            let name = within.map_or(QualName::new(None, Namespace::from(HTML), LocalName::from("body")), |n| self.html_name(self.x.get_element_name(n)));
            let f = self.html_in(t, Some(name));
            (f, self.x.first_child(f)) // it puts them in an <html>
        } else {
            let names: String = within.map_or(vec![], |n| self.x.namespaces_in_scope(n).collect()).into_iter().filter(|(p, _)| self.x.prefix_str(*p) != "xml").map(|(p, s)| {
                let p = self.x.prefix_str(p);
                format!(" xmlns{}{p}=\"{}\"", if p.is_empty() { "" } else { ":" }, self.x.namespace_str(s))
            }).collect();
            let f = self.x.parse(&format!("<x{names}>{t}</x>")).map_err(|_| Wrong(12, "XML fragment is not well-formed".into()))?;
            (f, self.x.first_child(f))
        };
        let new = self.x.new_document();
        while let Some(c) = from.and_then(|f| self.x.first_child(f)) { self.x.detach(c)?; self.x.append(new, c)? }
        self.x.remove(all)?;
        Ok(new)
    }
    // -- CSS and XPath
    fn css<T>(&self, t: &str, scope: Node, f: impl FnOnce(&mut dyn FnMut(Node) -> bool) -> T) -> Result<T, Wrong> {
        let l = SelectorList::parse(&Css, &mut cssparser::Parser::new(t), ParseRelative::No).map_err(|e| Wrong(12, format!("Invalid selector ({t}): {:?}", e.kind).into()))?;
        let mut caches = SelectorCaches::default();
        let mut c = MatchingContext::new(MatchingMode::Normal, None, &mut caches, if self.quirks { QuirksMode::Quirks } else { QuirksMode::NoQuirks }, NeedsSelectorFlags::No, MatchingForInvalidation::No);
        if self.x.is_element(scope) { c.scope_element = Some(selectors::Element::opaque(&E(self, scope))) }
        Ok(f(&mut |n| self.x.is_element(n) && matching::matches_selector_list(&l, E(self, n), &mut c)))
    }
    fn xpath(&mut self, n: Node, t: &str, more: &str) -> Result<Vec<Out>, Wrong> { // more: a prefix=namespace for each line
        let mut names: Vec<(String, String)> = vec![];
        if !self.html && let Some(e) = if self.x.is_element(n) { Some(n) } else { self.top() } { names.extend(self.x.namespaces_in_scope(e).map(|(p, s)| (self.x.prefix_str(p).into(), self.x.namespace_str(s).into())).filter(|k: &(String, String)| !k.0.is_empty())) }
        names.extend(more.lines().filter_map(|l| l.split_once('=')).map(|(p, s)| (p.into(), s.into())));
        let key = format!("{}{names:?}{t}", self.html);
        let bad = |e: &xee_xpath_compiler::error::Error| Wrong(0, format!("XPath: {} {}", e.code(), e.message()).into());
        let known = PATHS.with_borrow(|r| r.get(&key).cloned());
        let p = match known {
            Some(p) => p,
            None => {
                let mut c = StaticContextBuilder::default();
                if self.html { c.default_element_namespace(HTML); }
                for (p, s) in &names { c.add_namespace(p, s); }
                let p = Rc::new(xee_xpath_compiler::parse(c.build(), t).map_err(|e| bad(&e.error))?);
                PATHS.with_borrow_mut(|r| { if r.len() > 255 { r.clear() } r.insert(key, p.clone()) });
                p
            }
        };
        let mut c = p.dynamic_context_builder();
        c.context_node(n);
        c.documents(self.order.get_or_insert_with(DocumentsRef::new).clone());
        let r = p.runnable(&c.build()).many(&mut self.x).map_err(|e| bad(&e.error))?;
        r.iter().map(|i| Ok(match &i {
            Item::Node(n) => Out::Node(*n),
            Item::Function(_) => return wrong(0, "XPath: a map, an array or a function cannot come out: take what is inside with ?*"),
            Item::Atomic(Atomic::Boolean(b)) => Out::Bool(*b),
            Item::Atomic(Atomic::Integer(_, n)) if let Ok(n) = i64::try_from(&**n) => Out::Int(n),
            Item::Atomic(a) if let Ok(f) = f64::try_from(a.clone()) => Out::Real(f),
            _ => i.string_value(&self.x).unwrap_or_default().into()
        })).collect()
    }
}
thread_local! { static PATHS: RefCell<HashMap<String, Rc<Program>>> = RefCell::default(); }

struct Html<'a>(&'a Doc, Node);
impl Serialize for Html<'_> {
    fn serialize<S: Serializer>(&self, s: &mut S, scope: TraversalScope) -> io::Result<()> {
        let x = &self.0.x;
        for e in x.traverse(self.1) {
            if e.node() == self.1 && matches!(scope, TraversalScope::ChildrenOnly(_)) { continue }
            match (e, x.value(e.node())) {
                (NodeEdge::Start(n), Is::Element(e)) => {
                    let a: Vec<_> = x.attributes(n).iter().map(|(k, v)| (self.0.html_name(k), v)).collect();
                    s.start_elem(self.0.html_name(e.name()), a.iter().map(|(k, v)| (k, v.as_str())))?
                }
                (NodeEdge::End(_), Is::Element(e)) => s.end_elem(self.0.html_name(e.name()))?,
                (NodeEdge::Start(_), Is::Text(t)) => s.write_text(t.get())?,
                (NodeEdge::Start(_), Is::Comment(t)) => s.write_comment(t.get())?,
                (NodeEdge::Start(_), Is::ProcessingInstruction(p)) => s.write_processing_instruction(x.local_name_str(p.target()), p.data().unwrap_or(""))?,
                _ => {}
            }
        }
        Ok(())
    }
}
struct Sink { d: RefCell<Doc>, at: Node }
#[derive(Clone)]
struct H(Node, Rc<QualName>);
impl H { fn new(n: Node) -> H { H(n, QualName::new(None, Namespace::from(""), LocalName::from("")).into()) } }
impl Sink {
    fn put(&self, to: Node, what: html::NodeOrText<H>, before: Option<Node>) {
        let x = &mut self.d.borrow_mut().x;
        let n = match what {
            html::NodeOrText::AppendNode(h) => { if x.parent(h.0).is_some() { x.detach(h.0).unwrap() } h.0 }
            html::NodeOrText::AppendText(t) => {
                if let Some(l) = before.map_or_else(|| x.last_child(to), |b| x.previous_sibling(b)) && let Some(old) = x.text_mut(l) { old.get_mut().push_str(&t); return }
                x.new_text(&t)
            }
        };
        match before { Some(b) => x.insert_before(b, n), None => x.append(to, n) }.unwrap()
    }
    fn attrs(&self, n: Node, attrs: Vec<html::Attribute>) { let d = &mut *self.d.borrow_mut(); for a in attrs { let id = d.id(&a.name.ns, &a.name.local); if d.x.get_attribute(n, id).is_none() { d.x.set_attribute(n, id, &*a.value) } } }
}
impl html::TreeSink for Sink {
    type Handle = H; type Output = Self; type ElemName<'a> = ExpandedName<'a>;
    fn finish(self) -> Self { self }
    fn parse_error(&self, _: Cow<'static, str>) {}
    fn get_document(&self) -> H { H::new(self.at) }
    fn elem_name<'a>(&'a self, t: &'a H) -> ExpandedName<'a> { t.1.expanded() }
    fn create_element(&self, name: QualName, attrs: Vec<html::Attribute>, _: html::ElementFlags) -> H {
        let n = { let d = &mut *self.d.borrow_mut(); let id = d.id(&name.ns, &name.local); d.x.new_element(id) };
        self.attrs(n, attrs);
        H(n, name.into())
    }
    fn create_comment(&self, t: StrTendril) -> H { H::new(self.d.borrow_mut().x.new_comment(&t)) }
    fn create_pi(&self, target: StrTendril, t: StrTendril) -> H { let d = &mut *self.d.borrow_mut(); let id = d.id("", &target); H::new(d.x.new_processing_instruction(id, Some(&t))) }
    fn append(&self, p: &H, c: html::NodeOrText<H>) { self.put(p.0, c, None) }
    fn append_before_sibling(&self, s: &H, c: html::NodeOrText<H>) { let p = self.d.borrow().x.parent(s.0); if let Some(p) = p { self.put(p, c, Some(s.0)) } }
    fn append_based_on_parent_node(&self, e: &H, prev: &H, c: html::NodeOrText<H>) { let p = self.d.borrow().x.parent(e.0); if let Some(p) = p { self.put(p, c, Some(e.0)) } else { self.put(prev.0, c, None) } }
    fn append_doctype_to_document(&self, n: StrTendril, p: StrTendril, s: StrTendril) { self.d.borrow_mut().kind = Some([n.into(), p.into(), s.into()]) }
    fn get_template_contents(&self, t: &H) -> H { t.clone() } // they are its children
    fn same_node(&self, a: &H, b: &H) -> bool { a.0 == b.0 }
    fn set_quirks_mode(&self, m: html::QuirksMode) { self.d.borrow_mut().quirks = m == html::QuirksMode::Quirks }
    fn add_attrs_if_missing(&self, t: &H, attrs: Vec<html::Attribute>) { self.attrs(t.0, attrs) }
    fn remove_from_parent(&self, t: &H) { let x = &mut self.d.borrow_mut().x; if x.parent(t.0).is_some() { x.detach(t.0).unwrap() } }
    fn reparent_children(&self, n: &H, to: &H) { let x = &mut self.d.borrow_mut().x; while let Some(c) = x.first_child(n.0) { x.detach(c).unwrap(); x.append(to.0, c).unwrap() } }
}

#[derive(Clone, Debug, PartialEq, Eq, Default, Hash)]
struct T(String);
impl From<&str> for T { fn from(s: &str) -> T { T(s.into()) } }
impl AsRef<str> for T { fn as_ref(&self) -> &str { &self.0 } }
impl std::borrow::Borrow<str> for T { fn borrow(&self) -> &str { &self.0 } }
impl ToCss for T { fn to_css<W: fmt::Write>(&self, w: &mut W) -> fmt::Result { w.write_str(&self.0) } }
impl precomputed_hash::PrecomputedHash for T { fn precomputed_hash(&self) -> u32 { self.0.bytes().fold(5381, |h, b| h.wrapping_mul(33) ^ b as u32) } }
#[derive(Clone, Debug, PartialEq, Eq)]
enum State { Link, Checked, Disabled, Enabled, Required, Optional } // what a page says by itself
impl ToCss for State { fn to_css<W: fmt::Write>(&self, _: &mut W) -> fmt::Result { Ok(()) } }
impl NonTSPseudoClass for State { fn is_active_or_hover(&self) -> bool { false } fn is_user_action_state(&self) -> bool { false } }
#[derive(Clone, Debug, PartialEq, Eq)]
enum No {}
impl ToCss for No { fn to_css<W: fmt::Write>(&self, _: &mut W) -> fmt::Result { Ok(()) } }
impl PseudoElement for No {}
#[derive(Clone, Debug)]
struct Css;
impl SelectorImpl for Css { type ExtraMatchingData<'a> = (); type AttrValue = T; type Identifier = T; type LocalName = T; type NamespaceUrl = T; type NamespacePrefix = T; type BorrowedNamespaceUrl = str; type BorrowedLocalName = str; type NonTSPseudoClass = State; type PseudoElement = No; }
impl<'i> selectors::parser::Parser<'i> for Css {
    type Impl = Css; type Error = SelectorParseErrorKind;
    fn parse_is_and_where(&self) -> bool { true }
    fn parse_has(&self) -> bool { true }
    fn parse_nth_child_of(&self) -> bool { true }
    fn parse_non_ts_pseudo_class(&self, name: &str) -> Result<State, cssparser::ParseError<Self::Error>> {
        Ok(match &*name.to_ascii_lowercase() { "link" | "any-link" => State::Link, "checked" => State::Checked, "disabled" => State::Disabled, "enabled" => State::Enabled, "required" => State::Required, "optional" => State::Optional,
            _ => return Err(cssparser::ParseError::custom(SelectorParseErrorKind::UnsupportedPseudoClassOrElement)) })
    }
}
#[derive(Clone, Copy)]
struct E<'a>(&'a Doc, Node);
impl fmt::Debug for E<'_> { fn fmt(&self, _: &mut fmt::Formatter) -> fmt::Result { Ok(()) } }
impl<'a> E<'a> { fn or(self, n: Option<Node>) -> Option<Self> { n.map(|n| E(self.0, n)) } }
impl selectors::Element for E<'_> {
    type Impl = Css;
    fn opaque(&self) -> OpaqueElement { OpaqueElement::new(self.0.x.value(self.1)) }
    fn parent_element(&self) -> Option<Self> { self.or(self.0.x.parent(self.1).filter(|p| self.0.x.is_element(*p))) }
    fn parent_node_is_shadow_root(&self) -> bool { false }
    fn containing_shadow_host(&self) -> Option<Self> { None }
    fn is_pseudo_element(&self) -> bool { false }
    fn prev_sibling_element(&self) -> Option<Self> { self.or(self.0.near(self.0.x.previous_sibling(self.1), Doc::before)) }
    fn next_sibling_element(&self) -> Option<Self> { self.or(self.0.near(self.0.x.next_sibling(self.1), Doc::after)) }
    fn first_element_child(&self) -> Option<Self> { self.or(self.0.near(self.0.x.first_child(self.1), Doc::after)) }
    fn is_html_element_in_html_document(&self) -> bool { self.0.is_html(self.1) }
    fn has_local_name(&self, n: &str) -> bool { self.0.x.local_name_str(self.0.x.get_element_name(self.1)) == n }
    fn has_namespace(&self, n: &str) -> bool { self.0.x.uri_str(self.0.x.get_element_name(self.1)) == n }
    fn is_same_type(&self, o: &Self) -> bool { self.0.x.get_element_name(self.1) == self.0.x.get_element_name(o.1) }
    fn attr_matches(&self, _: &NamespaceConstraint<&T>, n: &T, op: &AttrSelectorOperation<&T>) -> bool { self.0.attr(self.1, &n.0).is_some_and(|v| op.eval_str(v)) }
    fn match_non_ts_pseudo_class(&self, p: &State, _: &mut MatchingContext<Css>) -> bool {
        let (name, has) = (self.0.x.local_name_str(self.0.x.get_element_name(self.1)), |a| self.0.attr(self.1, a).is_some());
        let form = ["button", "input", "select", "textarea", "optgroup", "option", "fieldset"].contains(&name);
        match p {
            State::Link => ["a", "area"].contains(&name) && has("href"),
            State::Checked => (name == "input" && has("checked")) || (name == "option" && has("selected")),
            State::Disabled => form && has("disabled"), State::Enabled => form && !has("disabled"),
            State::Required => form && has("required"), State::Optional => ["input", "select", "textarea"].contains(&name) && !has("required"),
        }
    }
    fn match_pseudo_element(&self, p: &No, _: &mut MatchingContext<Css>) -> bool { match *p {} }
    fn apply_selector_flags(&self, _: matching::ElementSelectorFlags) {}
    fn is_link(&self) -> bool { false }
    fn is_html_slot_element(&self) -> bool { false }
    fn has_id(&self, id: &T, c: CaseSensitivity) -> bool { self.0.attr(self.1, "id").is_some_and(|v| c.eq(v.as_bytes(), id.0.as_bytes())) }
    fn has_class(&self, n: &T, c: CaseSensitivity) -> bool { self.0.attr(self.1, "class").is_some_and(|v| v.split_ascii_whitespace().any(|w| c.eq(w.as_bytes(), n.0.as_bytes()))) }
    fn has_custom_state(&self, _: &T) -> bool { false }
    fn imported_part(&self, _: &T) -> Option<T> { None }
    fn is_part(&self, _: &T) -> bool { false }
    fn is_empty(&self) -> bool { self.0.x.first_child(self.1).is_none() }
    fn is_root(&self) -> bool { self.0.x.parent(self.1).is_some_and(|p| self.0.x.is_document(p)) }
    fn add_element_unique_hashes(&self, _: &mut BloomFilter) -> bool { false }
}

#[repr(C)]
pub struct Arg { t: i32, i: i64, s: Text, n: *const Held } // t: 0 null, 1 bool, 2 int, 4 text, 5 a node
impl Arg {
    fn text(&self) -> Cow<'_, str> { if self.t == 2 || (self.t == 1 && self.i != 0) { self.i.to_string().into() } else if self.t == 4 && self.s.len > 0 { String::from_utf8_lossy(unsafe { slice::from_raw_parts(self.s.s, self.s.len) }) } else { "".into() } }
    fn node(&self, d: &Doc) -> Result<Node, Wrong> { // of this document
        let h = unsafe { &*self.n };
        if !std::ptr::eq(h.d.as_ptr(), d) { wrong(4, "Wrong Document Error") } else if d.x.is_removed(h.n) { wrong(11, GONE) } else { Ok(h.n) }
    }
}
impl Doc {
    fn get(&mut self, n: Node, f: &str) -> Result<Option<Out>, Wrong> { // None: there is no such field
        let (x, k) = (&self.x, self.x.value_type(n));
        let (el, doc, attr, root) = (k == Kind::Element, k == Kind::Document, k == Kind::Attribute, n == self.root);
        let up = if attr { None } else { x.parent(n) };
        Ok(Some(match f {
            "nodeType" => Out::Int(match k { Kind::Element => 1, Kind::Attribute => 2, Kind::Text => 3, Kind::ProcessingInstruction => 7, Kind::Comment => 8, Kind::Document => if !root { 11 } else if self.html { 13 } else { 9 }, Kind::Namespace => 18 }),
            "nodeName" => match k { Kind::Text => "#text".into(), Kind::Comment => "#comment".into(), Kind::Document => if root { "#document" } else { "#document-fragment" }.into(), _ => self.tag(n).into() },
            "nodeValue" => self.data(n).into(),
            "textContent" => if root { Out::Nil } else { x.string_value(n).into() },
            "parentNode" => up.into(),
            "parentElement" => up.filter(|p| x.is_element(*p)).into(),
            "firstChild" => x.first_child(n).into(),
            "lastChild" => x.last_child(n).into(),
            "previousSibling" => x.previous_sibling(n).filter(|_| up.is_some()).into(),
            "nextSibling" => x.next_sibling(n).filter(|_| up.is_some()).into(),
            "childNodes" => x.children(n).collect::<Vec<_>>().into(),
            "ownerDocument" => if root { Out::Nil } else { self.root.into() },
            "isConnected" => (x.root(n) == self.root).into(),
            "baseURI" => self.url.as_str().into(),
            "children" if el || doc => x.children(n).filter(|c| x.is_element(*c)).collect::<Vec<_>>().into(),
            "childElementCount" if el || doc => x.children(n).filter(|c| x.is_element(*c)).count().into(),
            "firstElementChild" if el || doc => self.near(x.first_child(n), Doc::after).into(),
            "lastElementChild" if el || doc => self.near(x.last_child(n), Doc::before).into(),
            "previousElementSibling" if up.is_some() => self.near(x.previous_sibling(n), Doc::before).into(),
            "nextElementSibling" if up.is_some() => self.near(x.next_sibling(n), Doc::after).into(),
            "previousElementSibling" | "nextElementSibling" if !doc && !attr => Out::Nil,
            "tagName" if el => self.tag(n).into(),
            "id" if el => self.attr(n, "id").unwrap_or("").into(),
            "className" if el => self.attr(n, "class").unwrap_or("").into(),
            "attributes" if el => Out::Map(x.attributes(n).nodes().map(|a| (self.whole_of(a).into(), a.into())).collect()),
            "innerHTML" if el => self.markup(n, true)?,
            "outerHTML" if el => self.markup(n, false)?,
            "localName" if el || attr => x.local_name_str(x.node_name(n).unwrap()).into(),
            "namespaceURI" if el || attr => Some(x.uri_str(x.node_name(n).unwrap())).filter(|s| !s.is_empty()).into(),
            "prefix" if el || attr => self.whole_of(n).split_once(':').filter(|_| !x.uri_str(x.node_name(n).unwrap()).is_empty()).map(|p| p.0).into(),
            "name" if attr => self.whole_of(n).into_owned().into(),
            "value" if attr => self.data(n).into(),
            "ownerElement" if attr => x.parent(n).into(),
            "data" if !el && !doc && !attr => self.data(n).into(),
            "length" if !el && !doc && !attr => self.data(n).unwrap_or("").chars().count().into(),
            "target" if k == Kind::ProcessingInstruction => self.whole_of(n).into_owned().into(),
            "documentElement" if root => self.top().into(),
            "head" | "body" if root => self.part(f).into(),
            "title" if root => self.title().map_or(String::new(), |t| x.string_value(t).split_ascii_whitespace().collect::<Vec<_>>().join(" ")).into(),
            "doctype" if root => self.kind.as_ref().map(|k| Out::Map(["name", "publicId", "systemId"].iter().zip(k).map(|(a, b)| (a.to_string(), b.as_str().into())).collect())).into(),
            "URL" | "documentURI" if root => self.url.as_str().into(),
            "characterSet" | "charset" | "inputEncoding" | "xmlEncoding" if root => self.code.name().into(),
            "formatOutput" if root && !self.html => self.pretty.into(),
            _ => return Ok(None)
        }))
    }
    fn put(&mut self, n: Node, f: &str, v: &Arg) -> Result<bool, Wrong> { // false: it cannot be written
        let (el, doc, root) = (self.x.is_element(n), self.x.is_document(n), n == self.root);
        let t = v.text();
        match f {
            "textContent" if !root => self.text_set(n, &t)?,
            "nodeValue" if !el && !doc => self.text_set(n, &t)?,
            "nodeValue" | "textContent" => {}
            "value" if self.x.is_attribute_node(n) => self.text_set(n, &t)?,
            "data" if !el && !doc => self.text_set(n, &t)?,
            "id" if el => self.attr_set(n, "id", &t),
            "className" if el => self.attr_set(n, "class", &t),
            "innerHTML" if el => { let new = self.fragment(n, &t)?; self.clear(n); self.insert(n, new, None)?; self.loose(new) }
            "outerHTML" if el => {
                let Some(p) = self.x.parent(n) else { return Ok(true) };
                if p == self.root { return wrong(13, "Invalid Modification Error") }
                let new = self.fragment(p, &t)?;
                self.insert(p, new, Some(n))?; self.out(n); self.loose(n); self.loose(new)
            }
            "title" if root => {
                let e = match (self.title(), self.part("head")) { (Some(e), _) => e, (_, Some(h)) => { let e = self.element(HTML, "title")?; self.insert(h, e, None)?; e } _ => return Ok(true) };
                self.text_set(e, &t)?
            }
            "URL" | "documentURI" if root => self.url = t.into(),
            "characterSet" | "charset" | "inputEncoding" if root => match Encoding::for_label(t.as_bytes()) { Some(e) => self.code = e, None => return wrong(-1, "Invalid document encoding") },
            "formatOutput" if root && !self.html => self.pretty = v.i != 0,
            _ => return Ok(false)
        }
        Ok(true)
    }
    fn nodes(&mut self, a: &[Arg]) -> Result<Vec<Node>, Wrong> { a.iter().map(|v| if v.t == 5 { v.node(self) } else { Ok(self.x.new_text(&v.text())) }).collect() } // of append, before, and so on: a text becomes a node
    fn tokens(&self, n: Node) -> Vec<String> { let mut l = vec![]; for w in self.attr(n, "class").unwrap_or("").split_ascii_whitespace() { if !l.iter().any(|k| k == w) { l.push(w.to_string()) } } l }
    fn class(&mut self, n: Node, f: &str, a: &[Arg]) -> Result<Out, Wrong> { // the methods of classList
        let mut l = self.tokens(n);
        let words: Vec<_> = a.iter().filter(|v| v.t == 4).map(|v| v.text()).collect();
        if f != "contains" { for w in &words {
            if w.is_empty() { return wrong(12, "The empty string is not a valid token") }
            if w.contains(|c: char| c.is_ascii_whitespace()) { return wrong(5, "The token must not contain any ASCII whitespace") }
        } }
        let at = words.first().and_then(|w| l.iter().position(|k| k == w));
        let r = match f {
            "contains" => return Ok(at.is_some().into()),
            "add" => { for w in &words { if !l.iter().any(|k| k == w) { l.push(w.to_string()) } } Out::Nil }
            "remove" => { l.retain(|k| !words.iter().any(|w| w == k)); Out::Nil }
            "toggle" => {
                let on = if a.get(1).is_some_and(|v| v.t == 1) { a[1].i != 0 } else { at.is_none() };
                if on == at.is_some() { return Ok(on.into()) }
                if on { l.push(words[0].to_string()) } else { l.remove(at.unwrap()); }
                on.into()
            }
            "replace" => { let Some(at) = at else { return Ok(false.into()) }; l[at] = words[1].to_string(); let mut seen = vec![]; l.retain(|k| !seen.contains(k) && { seen.push(k.clone()); true }); true.into() }
            _ => return Ok(l.into()) // all of them
        };
        if self.attr(n, "class").is_some() || !l.is_empty() { self.attr_set(n, "class", &l.join(" ")) }
        Ok(r)
    }
    fn call(&mut self, n: Node, f: &str, a: &[Arg]) -> Result<Out, Wrong> {
        let t = |i: usize| a.get(i).map_or("".into(), |v: &Arg| v.text());
        let has = |i: usize| a.get(i).is_some_and(|v| v.t != 0);
        let el = self.x.is_element(n);
        if let Some(f) = f.strip_prefix("classList.") { return self.class(n, f, a) }
        let ns_id = |d: &Doc| d.x.namespace(&t(0)).and_then(|s| d.x.name_ns(&t(1), s)); // the name of the functions that end in NS
        Ok(match f {
            "hasChildNodes" => self.x.first_child(n).is_some().into(),
            "getRootNode" => self.x.root(n).into(),
            "contains" => (has(0) && a[0].node(self).is_ok_and(|m| self.x.ancestors(m).any(|p| p == n))).into(),
            "isSameNode" => (has(0) && a[0].node(self).is_ok_and(|m| m == n)).into(),
            "isEqualNode" => if !has(0) { false.into() } else if let Ok(m) = a[0].node(self) { self.x.deep_equal(n, m).into() } else {
                let h = unsafe { &*a[0].n };
                let m = self.import(&h.d.borrow(), h.n);
                let r = self.x.deep_equal(n, m);
                self.x.remove(m)?;
                r.into()
            }
            "cloneNode" => { let c = self.x.clone_with_prefixes(n); if a[0].i == 0 { self.clear(c) } c.into() }
            "importNode" => {
                let h = unsafe { &*a[0].n };
                let c = if let Ok(m) = a[0].node(self) { self.x.clone_with_prefixes(m) } else { self.import(&h.d.borrow(), h.n) };
                if a[1].i == 0 { self.clear(c) }
                c.into()
            }
            "normalize" => {
                for m in self.x.descendants(n).filter(|m| self.x.is_text(*m)).collect::<Vec<_>>() {
                    let t = self.data(m).unwrap_or("").to_string();
                    let before = self.x.previous_sibling(m).filter(|b| self.x.is_text(*b));
                    if let Some(b) = before.filter(|_| m != n) { self.moved().text_mut(b).unwrap().get_mut().push_str(&t) } else if !t.is_empty() || m == n { continue }
                    self.out(m); self.loose(m)
                }
                Out::Nil
            }
            "appendChild" => { let c = a[0].node(self)?; self.insert(n, c, None)?; c.into() }
            "insertBefore" => { let c = a[0].node(self)?; let b = if has(1) { Some(a[1].node(self)?) } else { None }; self.insert(n, c, b)?; c.into() }
            "removeChild" | "replaceChild" => {
                let c = a.last().unwrap().node(self)?;
                if self.x.parent(c) != Some(n) || self.x.is_attribute_node(c) { return wrong(8, "Not Found Error") }
                if f == "replaceChild" { let new = a[0].node(self)?; if new == c { return Ok(c.into()) } let next = self.x.next_sibling(c); self.out(c); if let Err(e) = self.insert(n, new, next.filter(|m| *m != new)) { self.insert(n, c, next)?; return Err(e) } } else { self.out(c) }
                c.into()
            }
            "append" | "replaceChildren" => { let l = self.nodes(a)?; if f != "append" { for c in self.x.children(n).filter(|c| !l.contains(c)).collect::<Vec<_>>() { self.out(c); self.loose(c) } } for c in l { self.insert(n, c, None)? } Out::Nil }
            "prepend" => { let l = self.nodes(a)?; let mut b = self.x.first_child(n); while let Some(m) = b && l.contains(&m) { b = self.x.next_sibling(m) } for c in l { self.insert(n, c, b)? } Out::Nil }
            "before" | "after" | "replaceWith" => {
                let Some(p) = self.x.parent(n) else { return Ok(Out::Nil) };
                let l = self.nodes(a)?;
                let mut b = if f == "before" { Some(n) } else { self.x.next_sibling(n) };
                while let Some(m) = b && l.contains(&m) { b = self.x.next_sibling(m) }
                if f == "replaceWith" && !l.contains(&n) { self.out(n) }
                for c in l { self.insert(p, c, b)? }
                Out::Nil
            }
            "remove" => { self.out(n); Out::Nil }
            "querySelector" => self.css(&t(0), n, |is| self.x.descendants(n).skip(1).find(|m| is(*m)))?.into(),
            "querySelectorAll" => self.css(&t(0), n, |is| self.x.descendants(n).skip(1).filter(|m| is(*m)).collect::<Vec<_>>())?.into(),
            "matches" => self.css(&t(0), n, |is| is(n))?.into(),
            "closest" => self.css(&t(0), n, |is| self.x.ancestors(n).find(|m| is(*m)))?.into(),
            "getElementsByTagName" => { let (q, low) = (t(0), t(0).to_ascii_lowercase()); self.elements(n, |m| q == "*" || self.whole_of(m) == if self.is_html(m) { &*low } else { &*q }) }
            "getElementsByTagNameNS" => { let (s, q) = (t(0), t(1)); self.elements(n, |m| { let (l, u) = self.x.name_ns_str(self.x.get_element_name(m)); (s == "*" || u == s) && (q == "*" || l == q) }) }
            "getElementsByClassName" => { let q = t(0); let q: Vec<_> = q.split_ascii_whitespace().collect(); self.elements(n, |m| !q.is_empty() && self.attr(m, "class").is_some_and(|c| q.iter().all(|w| c.split_ascii_whitespace().any(|k| k == *w)))) }
            "getElementById" => { let q = t(0); self.x.descendants(n).find(|m| self.attr(*m, "id") == Some(&q)).filter(|_| !q.is_empty()).into() }
            "hasAttributes" if el => (!self.x.attributes(n).is_empty()).into(),
            "getAttributeNames" if el => self.x.attributes(n).keys().map(|k| self.whole(n, k).into_owned()).collect::<Vec<_>>().into(),
            "getAttribute" if el => self.attr_id(n, &t(0)).and_then(|k| self.x.get_attribute(n, k)).into(),
            "getAttributeNS" if el => ns_id(self).and_then(|k| self.x.get_attribute(n, k)).into(),
            "getAttributeNode" if el => self.attr_id(n, &t(0)).and_then(|k| self.x.attributes(n).get_node(k)).into(),
            "getAttributeNodeNS" if el => ns_id(self).and_then(|k| self.x.attributes(n).get_node(k)).into(),
            "hasAttribute" if el => self.attr_id(n, &t(0)).is_some_and(|k| self.x.get_attribute(n, k).is_some()).into(),
            "hasAttributeNS" if el => ns_id(self).is_some_and(|k| self.x.get_attribute(n, k).is_some()).into(),
            "removeAttribute" if el => { let k = self.attr_id(n, &t(0)); self.attr_drop(n, k); Out::Nil }
            "removeAttributeNS" if el => { let k = ns_id(self); self.attr_drop(n, k); Out::Nil }
            "setAttribute" | "toggleAttribute" if el => {
                let q = t(0);
                name_ok(&q)?;
                let (known, old) = (self.attr_id(n, &q), self.is_html(n));
                let there = known.is_some_and(|k| self.x.get_attribute(n, k).is_some());
                if f == "toggleAttribute" {
                    let on = if has(1) { a[1].i != 0 } else { !there };
                    if !on { self.attr_drop(n, known) }
                    if !on || there { return Ok(on.into()) }
                }
                let id = match known { Some(k) if there => k, _ => self.id("", &if old { q.to_ascii_lowercase().into() } else { q }) };
                self.moved().set_attribute(n, id, if f == "setAttribute" { t(1) } else { "".into() });
                if f == "setAttribute" { Out::Nil } else { true.into() }
            }
            "setAttributeNS" if el => { let id = self.qualified(n, &t(0), &t(1))?; self.moved().set_attribute(n, id, t(2)); Out::Nil }
            "insertAdjacentElement" | "insertAdjacentText" | "insertAdjacentHTML" if el => {
                let (p, b) = match &*t(0).to_ascii_lowercase() { "beforebegin" => (self.x.parent(n), Some(n)), "afterbegin" => (Some(n), self.x.first_child(n)), "beforeend" => (Some(n), None), "afterend" => (self.x.parent(n), self.x.next_sibling(n)), _ => return wrong(12, "Syntax Error") };
                let Some(p) = p else { return Ok(Out::Nil) };
                let c = match f { "insertAdjacentElement" => a[1].node(self)?, "insertAdjacentText" => self.x.new_text(&t(1)), _ => self.fragment(p, &t(1))? };
                self.insert(p, c, b)?;
                if f == "insertAdjacentElement" { return Ok(c.into()) }
                self.loose(c);
                Out::Nil
            }
            "rename" if el => { let id = self.qualified(n, &t(0), &t(1))?; self.moved().set_element_name(n, id); Out::Nil }
            "getNodePath" => {
                let (mut path, mut at) = (String::new(), Some(n));
                while let Some(m) = at && !self.x.is_document(m) {
                    let k = self.x.value_type(m);
                    let word = match k { Kind::Text => "text()".into(), Kind::Comment => "comment()".into(), Kind::Attribute => format!("@{}", self.whole_of(m)), Kind::ProcessingInstruction => format!("processing-instruction('{}')", self.whole_of(m)), _ => self.whole_of(m).into_owned() };
                    let like = |s: &Node| self.x.value_type(*s) == k && self.x.node_name(*s) == self.x.node_name(m);
                    let (before, more) = if k == Kind::Attribute { (0, false) } else { (self.x.preceding_siblings(m).filter(|s| *s != m && like(s)).count(), self.x.following_siblings(m).any(|s| s != m && like(&s))) };
                    path = if before > 0 || more { format!("/{word}[{}]{path}", before + 1) } else { format!("/{word}{path}") };
                    at = self.x.parent(m)
                }
                if path.is_empty() { "/".into() } else { path.into() }
            }
            "lookupNamespaceURI" | "lookupPrefix" => {
                let of = if el { Some(n) } else if n == self.root { self.top() } else { self.x.parent(n) };
                let q = t(0);
                of.and_then(|e| self.x.namespaces_in_scope(e).map(|(p, s)| (self.x.prefix_str(p), self.x.namespace_str(s))).find(|(p, s)| if f == "lookupPrefix" { *s == q && !p.is_empty() } else { *p == q && !s.is_empty() })).map(|(p, s)| if f == "lookupPrefix" { p } else { s }).into()
            }
            "appendData" if self.data(n).is_some() => { let s = [self.data(n).unwrap_or(""), &t(0)].concat(); self.text_set(n, &s)?; Out::Nil }
            "substringData" | "insertData" | "deleteData" | "replaceData" | "splitText" if self.data(n).is_some() => { // in characters
                let all: Vec<char> = self.data(n).unwrap_or("").chars().collect();
                if a[0].i < 0 || a[0].i as usize > all.len() { return wrong(1, "Index Size Error") }
                let from = a[0].i as usize;
                let to = from + match f { "splitText" => all.len(), "insertData" => 0, _ => a[1].i.max(0) as usize }.min(all.len() - from);
                let part: String = all[from..to].iter().collect();
                if f == "substringData" { return Ok(part.into()) }
                let (head, tail): (String, String) = (all[..from].iter().collect(), all[to..].iter().collect());
                self.text_set(n, &(head + &t(if f == "insertData" { 1 } else { 2 }) + &tail))?;
                if f != "splitText" { return Ok(Out::Nil) }
                let (new, next) = (self.x.new_text(&part), self.x.next_sibling(n));
                if let Some(p) = self.x.parent(n) { self.insert(p, new, next)? }
                new.into()
            }
            "createElement" => { let q = t(0); let q = if self.html { Cow::Owned(q.to_ascii_lowercase()) } else { q }; if q.contains(':') { return wrong(5, "Invalid Character Error") } self.element(if self.html { HTML } else { "" }, &q)?.into() }
            "createElementNS" => self.element(&t(0), &t(1))?.into(),
            "createTextNode" | "createCDATASection" => self.x.new_text(&t(0)).into(),
            "createComment" => self.x.new_comment(&t(0)).into(),
            "createDocumentFragment" => self.x.new_document().into(),
            "createProcessingInstruction" => { name_ok(&t(0))?; let id = self.id("", &t(0)); self.x.new_processing_instruction(id, Some(&t(1))).into() }
            "saveHtml" => { let n = if has(0) { a[0].node(self)? } else { n }; let b = self.html_out(n, false); if self.code == UTF_8 { Out::Raw(b) } else { Out::Raw(self.code.encode(&String::from_utf8_lossy(&b)).0.into_owned()) } }
            "saveXml" => { let m = if has(0) { a[0].node(self)? } else { n }; let s = self.xml_out(m, !has(0), self.pretty)?; Out::Raw(self.code.encode(&s).0.into_owned()) }
            "query" => self.xpath(n, &t(0), &t(1))?.into(),
            "evaluate" => { let mut l = self.xpath(n, &t(0), &t(1))?; if l.len() == 1 && !matches!(l[0], Out::Node(_)) { l.pop().unwrap() } else { Out::List(l) } }
            _ => return wrong(0, format!("{} has no method {f}", self.tag(n)))
        })
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Say { f: unsafe extern "C" fn(*mut c_void, *mut c_void, *const Text, i32, i64, Text) -> *mut c_void, to: *mut c_void } // where, the array it goes in, its name there, what it is: as in Arg, and 3 a float, 6 a node that ph had, 7 an array, 8 an error, 9 nothing at all
impl Say {
    fn say(&self, within: *mut c_void, key: Option<&str>, kind: i32, i: i64, t: &[u8]) -> *mut c_void {
        let key = key.map(Text::from);
        unsafe { (self.f)(self.to, within, key.as_ref().map_or(std::ptr::null(), |k| k), kind, i, Text { s: t.as_ptr(), len: t.len() }) }
    }
    fn out(&self, d: &Shared, within: *mut c_void, key: Option<&str>, r: Out) {
        match r {
            Out::Nil => self.say(within, key, 0, 0, b""),
            Out::Bool(b) => self.say(within, key, 1, b as i64, b""),
            Out::Int(i) => self.say(within, key, 2, i, b""),
            Out::Real(f) => self.say(within, key, 3, f.to_bits() as i64, b""),
            Out::Text(t) => self.say(within, key, 4, 0, t.as_bytes()),
            Out::Raw(t) => self.say(within, key, 4, 0, &t),
            Out::Node(n) => {
                let known = d.borrow().held.get(&n).copied();
                if let Some(v) = known { self.say(within, key, 6, v as i64, b"") } else {
                    let v = self.say(within, key, 5, Box::into_raw(Box::new(Held { d: d.clone(), n })) as i64, b"");
                    d.borrow_mut().held.insert(n, v);
                    v
                }
            }
            Out::List(l) => { let a = self.say(within, key, 7, l.len() as i64, b""); for r in l { self.out(d, a, None, r) } a }
            Out::Map(l) => { let a = self.say(within, key, 7, l.len() as i64, b""); for (k, r) in l { self.out(d, a, Some(&k), r) } a }
        };
    }
    fn end(&self, d: &Shared, r: Result<Option<Out>, Wrong>) {
        match r { Ok(Some(r)) => self.out(d, std::ptr::null_mut(), None, r), Ok(None) => { self.say(std::ptr::null_mut(), None, 9, 0, b""); } Err(e) => { self.say(std::ptr::null_mut(), None, 8, e.0, e.1.as_bytes()); } }
    }
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn dom_new(say: Say, html: bool, text: *const Text, label: Text, url: Text) { // no text: an empty document
    let raw = |t: &Text| if t.len > 0 { unsafe { slice::from_raw_parts(t.s, t.len) } } else { b"" };
    let mut d = Doc::new(html);
    let r = match unsafe { text.as_ref() } { None => Ok(()), Some(t) => tried(|| decode(raw(t), &String::from_utf8_lossy(raw(&label)), html).and_then(|(t, e)| { d.code = e; d.read(&t) })).unwrap_or_else(|e| wrong(0, e)) };
    if url.len > 0 { d.url = String::from_utf8_lossy(raw(&url)).into() }
    let root = d.root;
    say.end(&Rc::new(d.into()), r.map(|_| Some(root.into())))
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn dom_do(say: Say, this: *const Held, how: i32, name: Text, args: *const Arg, n: usize) { // how: 0 reads a field, 1 writes it, 2 calls a method
    let (h, a) = unsafe { (&*this, if n > 0 { slice::from_raw_parts(args, n) } else { &[] }) };
    let Ok(f) = (unsafe { name.get() }) else { return };
    let r = tried(|| {
        let d = &mut *h.d.borrow_mut();
        if d.x.is_removed(h.n) { wrong(11, GONE) } else { match how {
            0 => d.get(h.n, f),
            1 => d.put(h.n, f, &a[0]).map(|ok| if ok { Some(Out::Nil) } else { None }),
            _ => d.call(h.n, f, a).map(Some)
        } }
    }).unwrap_or_else(|e| wrong(0, e));
    say.end(&h.d, r)
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn dom_end(h: *mut Held) { // ph has it no more
    let h = unsafe { Box::from_raw(h) };
    let d = &mut *h.d.borrow_mut();
    d.held.remove(&h.n);
    if !d.held.is_empty() { d.loose(h.n) }
}

// ---- Files that change: notify, and its debouncer that puts together what belongs together. They have threads of their own: what they see waits here, and ph is told once each time it asks
use notify_debouncer_full::{Config, DebounceEventResult, FileIdCache, RecommendedCache, file_id::FileId, new_debouncer_opt, notify};
use notify::{EventKind, PollWatcher, RecommendedWatcher, RecursiveMode, Watcher, event::{ModifyKind::Name, RenameMode}};
use std::{path::{MAIN_SEPARATOR_STR, Path, PathBuf}, sync::{Arc, Mutex}, time::{Duration, Instant}};
#[derive(Default)]
struct Seen { list: Vec<(&'static str, String, Option<String>)>, last: HashMap<String, &'static str>, told: HashMap<String, Instant>, asked: bool } // last: the last thing that happened to each path. told: when the program knew of it
impl Seen {
    fn add(&mut self, what: &'static str, p: String, from: Option<String>, at: Instant) {
        if what == "change" && self.told.get(&p).is_some_and(|t| *t >= at) { return } // who looked at it then has seen this one too
        let old = self.last.insert(p.clone(), what);
        if what == "change" && old.is_some_and(|o| o != "unlink") { self.last.insert(p, old.unwrap()); return } // it is new anyway, or it was said
        if old == Some(what) && what != "move" { return }
        self.list.push((what, p, from))
    }
}
pub struct Watched { seen: Arc<Mutex<Seen>>, stop: Box<dyn FnOnce()> }
#[derive(Default)]
struct Ids { all: RecommendedCache, new: Arc<Mutex<HashMap<PathBuf, (FileId, Instant, bool, bool)>>> } // Windows says that a file that goes to another directory is gone, and that another is new: who they are tells. new: of late, if it is gone, and if it was said already
impl Ids { fn note(&self, p: &Path, gone: bool) { if let Some(i) = self.all.cached_file_id(p) { self.new.lock().unwrap().insert(p.into(), (*i.as_ref(), Instant::now(), gone, false)); } } }
impl FileIdCache for Ids {
    fn cached_file_id(&self, p: &Path) -> Option<impl AsRef<FileId>> { self.all.cached_file_id(p) }
    fn add_path(&mut self, p: &Path, m: RecursiveMode) { self.all.add_path(p, m); self.note(p, false) }
    fn add_single_path(&mut self, p: &Path) { self.all.add_single_path(p); self.note(p, false) }
    fn remove_path(&mut self, p: &Path) { self.note(p, true); self.all.remove_path(p) }
}
#[derive(Clone, Copy)]
struct Tell(unsafe extern "C" fn(*mut c_void), *mut c_void);
unsafe impl Send for Tell {} // it is there until watch_end, and nobody tells after that
impl Tell { fn now(self) { unsafe { (self.0)(self.1) } } }
fn watching<W: Watcher + 'static>(roots: &[PathBuf], skip: Vec<glob::Pattern>, all: bool, delay: Duration, poll: Duration, seen: Arc<Mutex<Seen>>, tell: Tell) -> notify::Result<Box<dyn FnOnce()>> {
    let (from, ids, long) = (roots.to_vec(), Ids::default(), delay * 3 + Duration::from_secs(1));
    let how = Config::default().with_timeout(delay).with_notify_config(notify::Config::default().with_poll_interval(poll));
    let kept = move |p: &Path| { // the path as the program would write it, if it wants it
        let Some((r, p)) = from.iter().find_map(|r| Some((r, p.strip_prefix(r).ok()?))) else { return Some(p.to_string_lossy().into_owned()) };
        if skip.iter().any(|s| s.matches_path(p) || p.components().any(|c| s.matches(&c.as_os_str().to_string_lossy()))) { return None }
        let r = r.to_string_lossy();
        Some(if p.as_os_str().is_empty() { r.into() } else { format!("{}/{}", r.trim_end_matches('/'), p.to_string_lossy().replace(MAIN_SEPARATOR_STR, "/")) })
    };
    let new = ids.new.clone();
    let mut d = new_debouncer_opt::<_, W, _>(how, move |r: DebounceEventResult| {
        let (mut to, mut new) = (seen.lock().unwrap(), new.lock().unwrap());
        new.retain(|_, i| i.1.elapsed() < long);
        to.told.retain(|_, t| t.elapsed() < long);
        match r {
            Err(l) => for e in l { to.list.push(("error", e.to_string(), None)) },
            Ok(l) => for e in l {
                if e.need_rescan() { to.list.push(("lost", String::new(), None)) } // too many at once: some are missing
                if let (EventKind::Modify(Name(RenameMode::Both)), [a, b]) = (&e.kind, &e.paths[..]) {
                    match (kept(a), kept(b)) { (Some(a), Some(b)) => to.add("move", b, Some(a), e.time), (Some(a), _) => to.add("unlink", a, None, e.time), (_, Some(b)) => to.add("add", b, None, e.time), _ => {} }
                    continue
                }
                for p in &e.paths {
                    let Some(name) = kept(p) else { continue };
                    let what = match e.kind {
                        EventKind::Create(_) | EventKind::Modify(Name(RenameMode::To)) => "add",
                        EventKind::Remove(_) | EventKind::Modify(Name(RenameMode::From)) => "unlink",
                        EventKind::Modify(Name(_)) => if p.exists() { "add" } else { "unlink" },
                        EventKind::Modify(_) if !p.is_dir() => "change",
                        _ => continue
                    };
                    if what != "change" && let Some(&(id, _, _, said)) = new.get(p) {
                        if said { new.remove(p); continue }
                        if let Some((q, i)) = new.iter_mut().find(|(q, i)| i.0 == id && i.2 == (what == "add") && !i.3 && *q != p) && let Some(other) = kept(q) {
                            i.3 = true;
                            let (at, from) = if what == "add" { (name, other) } else { (other, name) };
                            to.add("move", at, Some(from), e.time);
                            continue
                        }
                    }
                    to.add(what, name, None, e.time)
                }
            }
        }
        if to.asked && !to.list.is_empty() { to.asked = false; tell.now() }
    }, ids)?;
    for r in roots { d.watch(r, if all { RecursiveMode::Recursive } else { RecursiveMode::NonRecursive })? }
    Ok(Box::new(move || d.stop_nonblocking()))
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn watch_new(paths: *const Text, n: usize, skip: *const Text, m: usize, all: bool, delay: f64, poll: f64, tell: unsafe extern "C" fn(*mut c_void), to: *mut c_void, wrong: unsafe extern "C" fn(*mut c_void, Text)) -> *mut Watched { // poll: seconds from a look to the next, where the system does not tell
    let list = |p: *const Text, n: usize| if n > 0 { unsafe { slice::from_raw_parts(p, n) } } else { &[] }.iter().map(|t| String::from_utf8_lossy(unsafe { slice::from_raw_parts(t.s, t.len) }).into_owned()).collect::<Vec<_>>();
    let (roots, seen) = (list(paths, n).into_iter().map(PathBuf::from).collect::<Vec<_>>(), Arc::<Mutex<Seen>>::default());
    let r = tried(|| {
        let skip = list(skip, m).iter().map(|s| glob::Pattern::new(s)).collect::<Result<Vec<_>, _>>().map_err(|e| e.to_string())?;
        (if poll > 0.0 { watching::<PollWatcher> } else { watching::<RecommendedWatcher> })(&roots, skip, all, Duration::from_secs_f64(delay), Duration::from_secs_f64(if poll > 0.0 { poll } else { 30.0 }), seen.clone(), Tell(tell, to)).map_err(|e| e.to_string())
    }).flatten();
    match r {
        Ok(stop) => Box::into_raw(Box::new(Watched { seen, stop })),
        Err(e) => { unsafe { wrong(to, e.as_str().into()) }; std::ptr::null_mut() }
    }
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn watch_take(w: &Watched, each: unsafe extern "C" fn(*mut c_void, Text, Text, Text), to: *mut c_void) { // all there is. Nothing: it will be told
    let mut s = w.seen.lock().unwrap();
    s.asked = s.list.is_empty();
    s.last.clear();
    let now = Instant::now();
    for (what, p, from) in std::mem::take(&mut s.list) {
        s.told.insert(p.clone(), now);
        unsafe { each(to, what.into(), p.as_str().into(), from.as_deref().unwrap_or("").into()) }
    }
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn watch_end(w: *mut Watched) { let w = unsafe { Box::from_raw(w) }; w.seen.lock().unwrap().asked = false; (w.stop)() }

// ---- Images: image reads and writes; fast_image_resize, jpeg-encoder and libwebp for what it does slowly or not at all. What to do is a list, as JSON: [["resize", 800], ["webp", {"quality": 80}]]
use fast_image_resize::{FilterType, ResizeAlg, ResizeOptions, Resizer};
use image::{ColorType, DynamicImage as Pic, ExtendedColorType, GenericImageView, ImageDecoder, ImageError, ImageFormat, ImageReader, ImageResult, Rgba, RgbaImage, codecs::png, imageops, metadata::Orientation};
use std::io::Cursor;
unsafe extern "C" { // of libwebp
    fn WebPEncodeRGBA(p: *const u8, w: i32, h: i32, line: i32, quality: f32, to: *mut *mut u8) -> usize;
    fn WebPEncodeLosslessRGBA(p: *const u8, w: i32, h: i32, line: i32, to: *mut *mut u8) -> usize;
    fn WebPFree(p: *mut u8);
}
type Res<T> = Result<T, String>;
fn why(e: impl ToString) -> String { e.to_string() }
fn at<'a>(j: &'a Json, k: &str) -> &'a Json { j.get(k).unwrap_or(&Json::Null) }
fn whole(j: &Json) -> Option<i64> { j.as_i64().or(j.as_f64().map(|f| f.round() as i64)) }
fn colour(j: &Json, or: [u8; 4]) -> Res<Rgba<u8>> { // "#rrggbb", a name of CSS, or its parts
    let part = |k, or| at(j, k).as_f64().unwrap_or(or);
    Ok(Rgba(match j {
        Json::Null => or,
        Json::String(s) if s == "transparent" => [0; 4],
        Json::String(s) => match s.strip_prefix('#') {
            Some(h) => cssparser::color::parse_hash_color(h.as_bytes()).map(|(r, g, b, a)| [r, g, b, (a * 255.0).round() as u8]),
            None => cssparser::color::parse_named_color(s).map(|(r, g, b)| [r, g, b, 255])
        }.map_err(|_| format!("{s} is not a colour"))?,
        _ => [part("r", 0.0) as u8, part("g", 0.0) as u8, part("b", 0.0) as u8, (part("alpha", 1.0) * 255.0).round() as u8]
    }))
}
fn place(j: &Json) -> (f64, f64) { // "right top", "southeast": 0 is the left or the top, 1 the other side
    let s = j.as_str().unwrap_or("");
    let one = |a: [&str; 2], b: [&str; 2]| if a.iter().any(|x| s.contains(x)) { 0.0 } else if b.iter().any(|x| s.contains(x)) { 1.0 } else { 0.5 };
    (one(["left", "west"], ["right", "east"]), one(["top", "north"], ["bottom", "south"]))
}
fn ready(p: Pic) -> Pic { // eight bits for each part, whatever it was
    match p { Pic::ImageLuma8(_) | Pic::ImageLumaA8(_) | Pic::ImageRgb8(_) | Pic::ImageRgba8(_) => p, p if p.color().has_alpha() => p.to_rgba8().into(), p => p.to_rgb8().into() }
}
fn each(p: Pic, f: impl Fn([f32; 3]) -> [f32; 3]) -> Pic {
    let (alpha, mut p) = (p.color().has_alpha(), p.to_rgba8());
    for x in p.pixels_mut() { let c = f([x[0] as f32, x[1] as f32, x[2] as f32]); for i in 0..3 { x[i] = c[i].round() as u8 } } // as: from 0 to 255 anyway
    if alpha { p.into() } else { Pic::from(p).to_rgb8().into() }
}
fn onto(p: &Pic, w: u32, h: u32, x: i64, y: i64, back: Rgba<u8>) -> Pic {
    let mut to = RgbaImage::from_pixel(w, h, back);
    if back[3] == 0 { imageops::replace(&mut to, &p.to_rgba8(), x, y) } else { imageops::overlay(&mut to, &p.to_rgba8(), x, y) }
    if back[3] == 255 { Pic::from(to).to_rgb8().into() } else { to.into() }
}
fn resize(p: Pic, w: Option<i64>, h: Option<i64>, o: &Json) -> Res<Pic> {
    let (sw, sh, fit) = (p.width() as f64, p.height() as f64, at(o, "fit").as_str().unwrap_or("cover"));
    let given = |v: Option<i64>| v.map(|v| if (1..=65535).contains(&v) { Ok(v as f64) } else { Err(format!("a side of {v} pixels")) }).transpose();
    let (w, h) = (given(w)?, given(h)?);
    let (mut tw, mut th) = (w.or(h.map(|h| sw * h / sh)).unwrap_or(sw), h.or(w.map(|w| sh * w / sw)).unwrap_or(sh));
    let (bw, bh) = (tw, th);
    if matches!(fit, "inside" | "contain" | "outside") { let k = if fit == "outside" { f64::max } else { f64::min }(tw / sw, th / sh); (tw, th) = (sw * k, sh * k) }
    if at(o, "withoutEnlargement") == true && (tw > sw || th > sh) { if matches!(fit, "cover" | "fill") { (tw, th) = (tw.min(sw), th.min(sh)) } else { (tw, th) = (sw, sh) } }
    if at(o, "withoutReduction") == true && (tw < sw || th < sh) { (tw, th) = (tw.max(sw), th.max(sh)) }
    let (tw, th) = (tw.round().max(1.0) as u32, th.round().max(1.0) as u32);
    let how = match at(o, "kernel").as_str().unwrap_or("lanczos3") {
        "nearest" => ResizeAlg::Nearest,
        k => ResizeAlg::Convolution(match k { "lanczos3" => FilterType::Lanczos3, "linear" => FilterType::Bilinear, "cubic" => FilterType::CatmullRom, "mitchell" => FilterType::Mitchell, "box" => FilterType::Box, _ => return Err(format!("there is no kernel {k}")) })
    };
    let mut to = Pic::new(tw, th, p.color());
    let mut opt = ResizeOptions::new().resize_alg(how);
    match fit { "cover" => opt = opt.fit_into_destination(Some(place(at(o, "position")))), "fill" | "inside" | "outside" | "contain" => {}, _ => return Err(format!("there is no fit {fit}")) }
    Resizer::new().resize(&p, &mut to, &opt).map_err(why)?;
    if fit != "contain" { return Ok(to) }
    let ((x, y), (w, h)) = (place(at(o, "position")), (bw.round() as u32, bh.round() as u32));
    Ok(onto(&to, w, h, ((w as f64 - tw as f64) * x).floor() as i64, ((h as f64 - th as f64) * y).floor() as i64, colour(at(o, "background"), [0, 0, 0, 255])?))
}
fn name_of(f: ImageFormat) -> &'static str { match f.extensions_str()[0] { "jpg" => "jpeg", e => e } }
fn format_of(f: &str) -> Res<&'static str> { if f == "raw" { Ok("raw") } else if f == "avif" { Ok("avif") } else { ImageFormat::from_extension(f).filter(|f| f.writing_enabled()).map(name_of).ok_or_else(|| format!("{f} cannot be written")) } }
type Head = (&'static str, Orientation, Option<Vec<u8>>);
#[repr(C)]
struct Avif { d: *mut c_void, w: u32, h: u32, turn: u8, alpha: bool, deep: u8, icc: Text }
unsafe extern "C" { // of stdlibx.c, over libavif. What they give is what is wrong, or null
    fn avif_open(a: *mut Avif, b: *const u8, len: usize, most: u64) -> *const c_char; // empty: it is something else
    fn avif_read(a: *mut Avif, to: *mut u8) -> *const c_char;
    fn avif_close(a: *mut Avif);
}
impl Drop for Avif { fn drop(&mut self) { unsafe { avif_close(self) } } }
enum Ours { Avif(Avif), Svg(Box<resvg::usvg::Tree>, f32) } // what image does not read
impl ImageDecoder for Ours {
    fn dimensions(&self) -> (u32, u32) { match self { Ours::Avif(a) => (a.w, a.h), Ours::Svg(t, k) => t.size().scale_by(*k).map_or((u32::MAX, u32::MAX), |s| (s.to_int_size().width(), s.to_int_size().height())) } }
    fn color_type(&self) -> ColorType { if matches!(self, Ours::Avif(Avif { alpha: false, .. })) { ColorType::Rgb8 } else { ColorType::Rgba8 } }
    fn original_color_type(&self) -> ExtendedColorType { match self { Ours::Avif(a) if a.deep > 8 => if a.alpha { ExtendedColorType::Rgba16 } else { ExtendedColorType::Rgb16 }, d => d.color_type().into() } }
    fn icc_profile(&mut self) -> ImageResult<Option<Vec<u8>>> { Ok(match self { Ours::Avif(a) if a.icc.len > 0 => Some(unsafe { slice::from_raw_parts(a.icc.s, a.icc.len) }.to_vec()), _ => None }) }
    fn orientation(&mut self) -> ImageResult<Orientation> { Ok(match self { Ours::Avif(a) => Orientation::from_exif(a.turn), _ => None }.unwrap_or(Orientation::NoTransforms)) }
    fn read_image(mut self, to: &mut [u8]) -> ImageResult<()> {
        let (w, h) = self.dimensions();
        match &mut self {
            Ours::Avif(a) => said(unsafe { avif_read(a, to.as_mut_ptr()) }).map_err(|e| ImageError::IoError(std::io::Error::other(e))),
            Ours::Svg(t, k) => {
                let mut p = resvg::tiny_skia::Pixmap::new(w, h).ok_or_else(|| ImageError::IoError(std::io::Error::other("it has no pixels")))?;
                resvg::render(t, resvg::tiny_skia::Transform::from_scale(*k, *k), &mut p.as_mut());
                to.copy_from_slice(&p.take_demultiplied());
                Ok(())
            }
        }
    }
    fn read_image_boxed(self: Box<Self>, to: &mut [u8]) -> ImageResult<()> { (*self).read_image(to) }
}
fn said(e: *const c_char) -> Res<()> { if e.is_null() { Ok(()) } else { Err(unsafe { std::ffi::CStr::from_ptr(e) }.to_string_lossy().into()) } }
fn svg(b: &[u8], o: &Json) -> Res<Ours> { // it can ask for no file: who wrote it is not always a friend. The fonts are those of the system, read the first time there is some text
    use resvg::usvg::{FontdbResolver, ImageHrefResolver, Options, Resolvers, Tree};
    static FONTS: std::sync::LazyLock<FontdbResolver> = std::sync::LazyLock::new(FontdbResolver::system);
    let from = Resolvers { image_href: ImageHrefResolver { resolve_data: ImageHrefResolver::default_data_resolver(), resolve_string: Box::new(|_, _, _| None) }, font: &*FONTS };
    Ok(Ours::Svg(Box::new(Tree::from_data(b, &Options::default(), &from).map_err(why)?), at(o, "density").as_f64().unwrap_or(72.0).clamp(1.0, 100000.0) as f32 / 72.0))
}
fn decoder<'a>(b: &'a [u8], o: &Json, most: u64) -> Res<(&'static str, Box<dyn ImageDecoder + 'a>)> {
    let mut a = Avif { d: std::ptr::null_mut(), w: 0, h: 0, turn: 1, alpha: false, deep: 8, icc: Text { s: std::ptr::null(), len: 0 } };
    match said(unsafe { avif_open(&mut a, b.as_ptr(), b.len(), most) }) { Ok(()) => return Ok(("avif", Box::new(Ours::Avif(a)))), Err(e) if e == "" => {}, Err(e) => return Err(e) }
    if b.strip_prefix(b"\xef\xbb\xbf").unwrap_or(b).trim_ascii_start().starts_with(b"<") { return Ok(("svg", Box::new(svg(b, o)?))) }
    let mut r = ImageReader::new(Cursor::new(b)).with_guessed_format().map_err(why)?;
    let f = r.format().ok_or("it is not an image of a known format")?;
    let mut limits = image::Limits::default();
    limits.max_alloc = Some(most.saturating_mul(8));
    r.limits(limits);
    Ok((name_of(f), Box::new(r.into_decoder().map_err(why)?)))
}
fn opened(plan: &Json, look: impl FnOnce(&mut dyn ImageDecoder, &Head, usize)) -> Res<(Pic, Option<&'static str>)> {
    let o = at(plan, "o");
    let most = at(o, "limitInputPixels").as_u64().unwrap_or(0x3fff * 0x3fff);
    if let Some(n) = plan.get("create") {
        let (w, h) = (at(n, "width").as_u64().unwrap_or(0), at(n, "height").as_u64().unwrap_or(0));
        if w < 1 || h < 1 || w.saturating_mul(h) > most { return Err(format!("an image of {w} by {h} pixels")) }
        let c = colour(at(n, "background"), [0, 0, 0, 255])?;
        let p = Pic::from(RgbaImage::from_pixel(w as u32, h as u32, c));
        return Ok((if c[3] == 255 { p.to_rgb8().into() } else { p }, None));
    }
    let own;
    let b = match at(plan, "bytes").as_array() { Some(b) => unsafe { slice::from_raw_parts(b[0].as_u64().unwrap() as usize as *const u8, b[1].as_u64().unwrap() as usize) }, None => { let f = at(plan, "file").as_str().unwrap_or(""); own = std::fs::read(f).map_err(|_| format!("Cannot open file '{f}'"))?; &own } }; // ph holds the bytes
    let (f, mut d) = decoder(b, o, most)?;
    let head = (f, d.orientation().map_err(why)?, d.icc_profile().map_err(why)?);
    let (w, h) = d.dimensions();
    look(&mut *d, &head, b.len());
    if w as u64 * h as u64 > most { return Err(format!("it has {w} by {h} pixels, more than limitInputPixels")) }
    if at(plan, "look") == true { return Ok((Pic::new_rgb8(0, 0), Some(f))) }
    let mut p = ready(Pic::from_decoder(d).map_err(why)?);
    if let Some(from) = head.2.as_deref().and_then(|i| moxcms::ColorProfile::new_from_slice(i).ok()) && p.color().has_color() { // to sRGB, that everybody understands
        let (l, mut to) = (if p.color().has_alpha() { moxcms::Layout::Rgba } else { moxcms::Layout::Rgb }, vec![0; p.as_bytes().len()]);
        if from.color_space == moxcms::DataColorSpace::Rgb && let Ok(t) = from.create_transform_8bit(l, &moxcms::ColorProfile::new_srgb(), l, Default::default()) && t.transform(p.as_bytes(), &mut to).is_ok() {
            p = if p.color().has_alpha() { RgbaImage::from_raw(w, h, to).unwrap().into() } else { image::RgbImage::from_raw(w, h, to).unwrap().into() }
        }
    }
    if at(o, "autoOrient") != false { p.apply_orientation(head.1) }
    Ok((p, Some(f)))
}
fn drawn(plan: &Json) -> Res<(Pic, Option<&'static str>, Option<(&'static str, &Json)>)> { // and the format it asked for
    let (mut p, from) = opened(plan, |_, _, _| {})?;
    let mut to = None;
    for o in at(plan, "ops").as_array().into_iter().flatten() {
        let (all, name, a, o) = (o, o[0].as_str().unwrap_or(""), &o[1], o.as_array().and_then(|o| o.last()).filter(|o| o.is_object()).unwrap_or(&o[1]));
        let (n, side) = (a.as_f64(), |k| whole(at(o, k)).or(whole(a)).unwrap_or(0).clamp(0, 65535));
        p = match name {
            "resize" => resize(p, whole(at(o, "width")).or(whole(a)), whole(at(o, "height")).or(whole(&all[2])), o)?,
            "extract" => {
                let (x, y, w, h) = (side("left"), side("top"), side("width"), side("height"));
                if w < 1 || h < 1 || x + w > p.width() as i64 || y + h > p.height() as i64 { return Err("extract(): the area is outside the image".into()) }
                p.crop_imm(x as u32, y as u32, w as u32, h as u32)
            }
            "extend" => { let (l, t) = (side("left"), side("top")); onto(&p, p.width() + (l + side("right")) as u32, p.height() + (t + side("bottom")) as u32, l, t, colour(at(o, "background"), [0, 0, 0, 255])?) }
            "trim" => {
                let (q, k) = (p.to_rgba8(), at(o, "threshold").as_i64().unwrap_or(10));
                let c = colour(at(o, "background"), q.get_pixel(0, 0).0)?;
                let (mut x, mut y, mut r, mut b) = (u32::MAX, u32::MAX, 0, 0);
                for (i, j, v) in q.enumerate_pixels() { if (0..4).any(|n| (v[n] as i64 - c[n] as i64).abs() > k) { x = x.min(i); y = y.min(j); r = r.max(i + 1); b = b.max(j + 1) } }
                if r > 0 { p.crop_imm(x, y, r - x, b - y) } else { p }
            }
            "rotate" => match whole(a).unwrap_or(0).rem_euclid(360) { 0 => p, 90 => p.rotate90(), 180 => p.rotate180(), 270 => p.rotate270(), _ => return Err("rotate(): only by 90, 180 or 270 degrees".into()) },
            "flip" => p.flipv(),
            "flop" => p.fliph(),
            "blur" => p.fast_blur(n.unwrap_or(1.0).clamp(0.3, 1000.0) as f32),
            "sharpen" => p.unsharpen(n.unwrap_or(1.0).clamp(0.3, 100.0) as f32, 0),
            "greyscale" => p.grayscale(),
            "negate" => { p.invert(); p }
            "gamma" => { let g = 1.0 / n.unwrap_or(2.2) as f32; each(p, |c| c.map(|v| (v / 255.0).powf(g) * 255.0)) }
            "linear" => { let (k, b) = (n.unwrap_or(1.0) as f32, all[2].as_f64().unwrap_or(0.0) as f32); each(p, |c| c.map(|v| v * k + b)) }
            "modulate" => { // as the filters of CSS do
                let get = |k, or| at(o, k).as_f64().unwrap_or(or) as f32;
                let (l, s, (sin, cos)) = (get("brightness", 1.0), get("saturation", 1.0), get("hue", 0.0).to_radians().sin_cos());
                each(p, |c| {
                    let y = c[0] * 0.213 + c[1] * 0.715 + c[2] * 0.072;
                    let [r, g, b] = c.map(|v| y + (v - y) * s);
                    [y + (r - y) * cos - (0.213 * r + 0.715 * g - 0.928 * b) * sin, y + (g - y) * cos + (0.143 * r + 0.140 * g - 0.283 * b) * sin, y + (b - y) * cos + (-0.787 * r + 0.715 * g + 0.072 * b) * sin].map(|v| v * l)
                })
            }
            "flatten" => onto(&p, p.width(), p.height(), 0, 0, colour(at(o, "background"), [0, 0, 0, 255])?),
            "removeAlpha" => p.to_rgb8().into(),
            "ensureAlpha" => p.to_rgba8().into(),
            "composite" => {
                let mut q = p.to_rgba8();
                for i in a.as_array().into_iter().flatten() {
                    let (mut top, ..) = drawn(at(i, "input"))?;
                    if let Some(k) = at(i, "opacity").as_f64() { let mut t = top.to_rgba8(); for v in t.pixels_mut() { v[3] = (v[3] as f64 * k).round() as u8 } top = t.into() }
                    let ((x, y), top) = (place(at(i, "gravity")), top.to_rgba8());
                    if at(i, "tile") == true { for y in (0..q.height()).step_by(top.height() as usize) { for x in (0..q.width()).step_by(top.width() as usize) { imageops::overlay(&mut q, &top, x as i64, y as i64) } } continue }
                    let along = |k, x: f64, big: u32, small: u32| whole(at(i, k)).unwrap_or(((big as f64 - small as f64) * x).floor() as i64);
                    let (x, y) = (along("left", x, q.width(), top.width()), along("top", y, q.height(), top.height()));
                    imageops::overlay(&mut q, &top, x, y)
                }
                if p.color().has_alpha() { q.into() } else { Pic::from(q).to_rgb8().into() }
            }
            f => { to = Some((format_of(f)?, o)); p }
        }
    }
    Ok((p, from, to))
}
fn written(p: &Pic, f: &str, o: &Json) -> Res<Vec<u8>> {
    let (q, (w, h), mut b) = (at(o, "quality").as_f64().unwrap_or(80.0).clamp(1.0, 100.0), p.dimensions(), vec![]);
    let most = match f { "jpeg" => 65535, "webp" => 16383, "gif" | "avif" => 65535, "ico" => 256, _ => u32::MAX };
    if w.max(h) > most { return Err(format!("{f}: a side cannot be longer than {most} pixels")) }
    match f {
        "raw" => b = p.as_bytes().to_vec(),
        "avif" => {
            use ravif::{Encoder, Img, RGB8, RGBA8};
            let e = Encoder::new().with_quality(at(o, "quality").as_f64().unwrap_or(60.0).clamp(1.0, 100.0) as f32).with_speed(10 - at(o, "effort").as_u64().unwrap_or(4).min(9) as u8);
            let (w, h) = (w as usize, h as usize);
            b = if p.color().has_alpha() { e.encode_rgba(Img::new(&p.to_rgba8().pixels().map(|p| RGBA8::new(p[0], p[1], p[2], p[3])).collect::<Vec<_>>(), w, h)) } else { e.encode_rgb(Img::new(&p.to_rgb8().pixels().map(|p| RGB8::new(p[0], p[1], p[2])).collect::<Vec<_>>(), w, h)) }.map_err(why)?.avif_file
        }
        "jpeg" => {
            use jpeg_encoder::{ColorType, Encoder, SamplingFactor};
            let p = if p.color().has_alpha() { onto(p, w, h, 0, 0, Rgba([0, 0, 0, 255])) } else { p.clone() };
            let mut e = Encoder::new(&mut b, q as u8);
            e.set_sampling_factor(if at(o, "chromaSubsampling") == "4:4:4" { SamplingFactor::F_1_1 } else { SamplingFactor::F_2_2 });
            e.set_optimized_huffman_tables(true);
            e.set_progressive(at(o, "progressive") == true);
            e.encode(p.as_bytes(), w as u16, h as u16, if p.color().has_color() { ColorType::Rgb } else { ColorType::Luma }).map_err(why)?
        }
        "png" => p.write_with_encoder(png::PngEncoder::new_with_quality(&mut b, match at(o, "compressionLevel").as_u64().unwrap_or(6) { 0 => png::CompressionType::Uncompressed, n => png::CompressionType::Level(n.min(9) as u8) }, png::FilterType::Adaptive)).map_err(why)?,
        "webp" => unsafe {
            let (p, mut to) = (p.to_rgba8(), std::ptr::null_mut());
            let n = if at(o, "lossless") == true { WebPEncodeLosslessRGBA(p.as_ptr(), w as i32, h as i32, w as i32 * 4, &mut to) } else { WebPEncodeRGBA(p.as_ptr(), w as i32, h as i32, w as i32 * 4, q as f32, &mut to) };
            if n == 0 { return Err("webp: it could not be written".into()) }
            b.extend_from_slice(slice::from_raw_parts(to, n));
            WebPFree(to)
        },
        _ => {
            let f = ImageFormat::from_extension(f).unwrap();
            (if f == ImageFormat::Gif || f == ImageFormat::Ico { Pic::from(p.to_rgba8()) } else { p.clone() }).write_to(&mut Cursor::new(&mut b), f).map_err(why)?
        }
    }
    Ok(b)
}
#[derive(Default)]
pub struct Made { info: String, bytes: Vec<u8>, wrong: bool }
#[unsafe(no_mangle)]
pub unsafe extern "C" fn image_run(plan: Text, path: Text) -> *mut Made { // on another thread. With a path it writes there, and gives only what it is
    let r = tried(|| -> Res<Made> {
        let plan: Json = serde_json::from_str(&unsafe { plan.get() }.map_err(why)?).map_err(why)?;
        if at(&plan, "look") == true {
            let mut info = Json::Null;
            opened(&plan, |d, (f, turn, icc), size| { let ((w, h), c) = (d.dimensions(), d.original_color_type()); info = serde_json::json!({ "format": f, "size": size, "width": w, "height": h, "channels": c.channel_count(), "depth": c.bits_per_pixel() / c.channel_count() as u16, "hasAlpha": d.color_type().has_alpha(), "hasProfile": icc.is_some(), "orientation": turn.to_exif() }) })?;
            return Ok(Made { info: info.to_string(), ..Default::default() });
        }
        let path = unsafe { path.get() }.map_err(why)?;
        let (p, from, to) = drawn(&plan)?;
        let ext = Path::new(path).extension().map(|e| e.to_string_lossy().to_lowercase());
        let (f, o) = match (to, &ext) { (Some(t), _) => t, (None, Some(e)) => (format_of(e)?, &Json::Null), _ => (from.filter(|f| *f != "svg").unwrap_or("png"), &Json::Null) };
        let b = written(&p, f, o)?;
        let info = serde_json::json!({ "format": f, "width": p.width(), "height": p.height(), "channels": p.color().channel_count(), "size": b.len() }).to_string();
        if path != "" { std::fs::write(path, &b).map_err(|e| format!("Cannot write file '{path}': {e}"))?; return Ok(Made { info, ..Default::default() }) }
        Ok(Made { info, bytes: b, wrong: false })
    }).flatten();
    Box::into_raw(Box::new(r.unwrap_or_else(|e| Made { info: e, bytes: vec![], wrong: true })))
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn image_made(m: *mut Made, to: unsafe extern "C" fn(*mut c_void, bool, Text, Text), x: *mut c_void) { let m = unsafe { Box::from_raw(m) }; unsafe { to(x, m.wrong, m.info.as_str().into(), Text { s: m.bytes.as_ptr(), len: m.bytes.len() }) } }

// ---- Mail and its MIME parts: mail-parser and mail-builder. What is in the parts goes apart from the JSON, since it can be anything
use mail_builder::{MessageBuilder, headers::{Header as _, address::Address, content_type::ContentType, date::Date, message_id::{MessageId, generate_message_id_header}, text::Text as Words}, mime::MimePart};
use mail_parser::{HeaderForm, MessageParser};
type Take = unsafe extern "C" fn(*mut c_void, Text, *const Text, usize);
#[unsafe(no_mangle)]
pub unsafe extern "C" fn mail_parse(t: Text, to: Take, x: *mut c_void) { // nothing at all if there is no header in it
    let raw = unsafe { slice::from_raw_parts(t.s, t.len) };
    let _ = tried(|| {
        let Some(m) = MessageParser::default().parse(raw).filter(|m| !m.headers().is_empty()) else { return };
        let (mut j, mut heads, mut parts, mut data) = (serde_json::Map::new(), serde_json::Map::new(), vec![], vec![]);
        for h in m.headers().iter() {
            let (k, v) = (h.raw_name().to_lowercase(), Json::from(h.parse_as(HeaderForm::Text).value().as_text().map_or_else(|| String::from_utf8_lossy(h.raw_value()).trim().into(), String::from)));
            match heads.get_mut(&k) { Some(Json::Array(a)) => a.push(v), Some(o) => *o = Json::Array(vec![o.take(), v]), None => { heads.insert(k, v); } }
        }
        j.insert("headers".into(), heads.into());
        j.insert("subject".into(), m.subject().into());
        j.insert("date".into(), m.date().map(|d| d.to_timestamp()).into());
        j.insert("message_id".into(), m.message_id().into());
        for (k, l) in [("from", m.from()), ("to", m.to()), ("cc", m.cc()), ("bcc", m.bcc()), ("reply_to", m.reply_to())] {
            j.insert(k.into(), l.map_or(vec![], |l| l.mailboxes().map(|b| serde_json::json!({ "name": b.name(), "address": b.address() })).collect()).into());
        }
        for (k, l) in [("in_reply_to", m.in_reply_to()), ("references", m.references())] { j.insert(k.into(), l.map_or(vec![], |l| l.iter().map(Json::from).collect()).into()); }
        j.insert("text".into(), Some(m.text_bodies().collect::<Vec<_>>()).filter(|l| !l.is_empty()).map(|l| l.join("\n")).into());
        j.insert("html".into(), m.html_body().next().filter(|p| p.is_content_type("text", "html")).and_then(|p| p.html_utf8()).into());
        for p in m.root().parts().filter(|p| !p.is_multipart() && (p.is_attachment() || !p.is_text())) {
            let kind = p.content_type().map_or(if p.is_message() { "message/rfc822".into() } else { "text/plain".into() }, |c| c.subtype().map_or(c.ctype().into(), |s| format!("{}/{s}", c.ctype())).to_lowercase());
            parts.push(serde_json::json!({ "name": p.attachment_name(), "type": kind, "cid": p.content_id(), "inline": p.content_disposition().is_some_and(|d| d.is_inline()) }));
            data.push(match p.nested() { Some(n) => n.raw().to_vec(), None => p.decoded().into_owned() });
        }
        j.insert("attachments".into(), parts.into());
        let data = data.iter().map(|d| Text { s: d.as_ptr(), len: d.len() }).collect::<Vec<_>>();
        unsafe { to(x, Json::from(j).to_string().as_str().into(), data.as_ptr(), data.len()) }
    });
}
fn people(j: &Json) -> Option<Address<'_>> { // "a@b", "Name <a@b>, …", {"name", "address"}, or a list of them
    match j {
        Json::String(s) => {
            let l = HeaderForm::Addresses.parse(s.as_bytes()).value().as_address().map_or(vec![], |l| l.mailboxes().filter_map(|b| Some(Address::new_address(b.name().map(String::from), b.address()?.to_string()))).collect::<Vec<_>>());
            if l.is_empty() { None } else { Some(Address::new_list(l)) }
        }
        Json::Array(a) => { let l = a.iter().filter_map(people).flat_map(|a| match a { Address::List(l) => l, a => vec![a] }).collect::<Vec<_>>(); if l.is_empty() { None } else { Some(Address::new_list(l)) } }
        j => Some(Address::new_address(at(j, "name").as_str().filter(|n| !n.is_empty()), at(j, "address").as_str()?))
    }
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn mail_build(j: Text, data: *const Text, n: usize, to: Take, x: *mut c_void) { // the reverse. data: of the attachments
    let data = if n > 0 { unsafe { slice::from_raw_parts(data, n) } } else { &[] };
    let _ = tried(|| {
        let Some(j) = unsafe { j.get() }.ok().and_then(|j| serde_json::from_str::<Json>(&j).ok()) else { return };
        let list = |k| match at(&j, k) { Json::String(s) => vec![s.clone()], Json::Array(a) => a.iter().filter_map(|s| Some(s.as_str()?.to_string())).collect(), _ => vec![] };
        let mut m = MessageBuilder::new();
        for (k, name) in [("from", "From"), ("reply_to", "Reply-To"), ("to", "To"), ("cc", "Cc"), ("bcc", "Bcc")] { if let Some(a) = people(at(&j, k)) { m = m.header(name, a) } }
        if let Some(s) = at(&j, "subject").as_str() { m = m.subject(s) }
        if let Some(d) = at(&j, "date").as_i64() { m = m.date(Date::new(d)) }
        let id = at(&j, "message_id").as_str().map_or_else(|| { // the library would put the name of this computer in it
            let mut id = vec![];
            let from = people(at(&j, "from")).and_then(|a| match a { Address::List(l) => l.into_iter().next(), a => Some(a) });
            generate_message_id_header(&mut id, match &from { Some(Address::Address(a)) => a.email.rsplit('@').next().unwrap_or("localhost"), _ => "localhost" });
            String::from_utf8_lossy(&id).trim_matches(['<', '>']).to_string()
        }, String::from);
        m = m.message_id(id);
        for (k, name) in [("in_reply_to", "In-Reply-To"), ("references", "References")] { let l = list(k); if !l.is_empty() { m = m.header(name, MessageId::from(l)) } }
        if let Some(h) = at(&j, "headers").as_object() {
            let own = ["from", "reply-to", "to", "cc", "bcc", "subject", "date", "message-id", "in-reply-to", "references", "mime-version", "content-type", "content-transfer-encoding", "content-disposition"];
            for (k, v) in h { if !own.contains(&k.to_lowercase().as_str()) { for v in v.as_array().map_or(slice::from_ref(v), |a| a) { m = m.header(k.clone(), Words::new(v.as_str().map_or(v.to_string(), String::from))) } } }
        }
        if let Some(s) = at(&j, "text").as_str() { m = m.text_body(s) }
        if let Some(s) = at(&j, "html").as_str() { m = m.html_body(s) }
        for (a, d) in at(&j, "attachments").as_array().into_iter().flatten().zip(data) {
            let (name, kind) = (at(a, "name").as_str(), at(a, "type").as_str().unwrap_or("application/octet-stream"));
            let inline = at(a, "inline") == true;
            let mut how = ContentType::new(if inline { "inline" } else { "attachment" });
            if let Some(n) = name { how = how.attribute("filename", n) }
            let mut p = MimePart::new(ContentType::new(kind), unsafe { slice::from_raw_parts(d.s, d.len) }).header("Content-Disposition", how);
            if let Some(c) = at(a, "cid").as_str() { p = p.cid(c) }
            m.attachments.get_or_insert_default().push(p)
        }
        if let Ok(b) = m.write_to_vec() { unsafe { to(x, Text { s: b.as_ptr(), len: b.len() }, std::ptr::null(), 0) } }
    });
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn mail_words(t: Text, write: bool, to: Take, x: *mut c_void) { // a header with its =?UTF-8?…?= words
    let raw = unsafe { slice::from_raw_parts(t.s, t.len) };
    let _ = tried(|| {
        let mut b = vec![];
        if write { Words::new(String::from_utf8_lossy(raw)).write_header(&mut b, 0); b.truncate(b.trim_ascii_end().len()) } else if let Some(t) = HeaderForm::Text.parse(raw).value().as_text() { b.extend_from_slice(t.as_bytes()) }
        unsafe { to(x, Text { s: b.as_ptr(), len: b.len() }, std::ptr::null(), 0) }
    });
}
