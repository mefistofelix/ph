// The libraries in Rust that stdlibx.c uses, in one archive with one runtime. Turso has its own functions for C, the others have them here.
extern crate turso_sdk_kit;
use jsonata_rs::{Context, Error, Expression, FunctionContext, ValueRef};
use serde_json::Value as Json;
use std::{cell::RefCell, collections::HashMap, ffi::c_void, rc::Rc, slice, str};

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
#[unsafe(no_mangle)]
pub unsafe extern "C" fn jsonata_run(e: Text, data: Text, bind: *const Bind, n: usize, call: unsafe extern "C" fn(*mut c_void, i32, Text) -> Text, to: *mut c_void) {
    let ph = Ph(call, to);
    match unsafe { jsonata(e, data, if n > 0 { slice::from_raw_parts(bind, n) } else { &[] }, ph) } {
        Ok(Some(t)) => ph.call(-1, &t),
        Ok(None) => ph.call(-2, ""),
        Err(e) => ph.call(-3, &e.to_string()),
    };
}
