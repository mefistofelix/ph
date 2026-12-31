// The programs of `task bench` for Bun: see bench.ph
import { dlopen, FFIType, ptr } from "bun:ffi"; import { Database } from "bun:sqlite"; import fs from "fs";
const [groups = "", times = 1, ...more] = process.argv.slice(2);
if (groups == "web") web(+times, ...more);

const mix = {
  loop() { let s = 0; for (let i = 0; i < 20000000; i++) s += i % 7; return s },
  sieve: () => sieve(2000000),
  hash() { const n = 1000000, h = {}; for (let i = 0; i < n; i++) { const k = "k" + i % 1000; h[k] = (h[k] ?? 0) + i } let s = 0; for (const k in h) s += h[k]; return s },
  text() { let s = ""; for (let i = 0; i < 3000000; i++) s += "ab"; return s.length } };
function sieve(n) { const a = []; for (let i = 0; i <= n; i++) a.push(true); for (let i = 2; i * i <= n; i++) if (a[i]) for (let j = i * i; j <= n; j += i) a[j] = false; let c = 0; for (let i = 2; i <= n; i++) if (a[i]) c++; return c }
const list = () => { const a = []; for (let i = 0; i < 1000; i++) a.push(i); return a };
const array = {
  read() { const a = list(); let s = 0; for (let r = 0; r < 5000; r++) for (let i = 0; i < 1000; i++) s += a[i]; return s },
  write() { const a = list(); for (let r = 0; r < 5000; r++) for (let i = 0; i < 1000; i++) a[i] = a[i] + 1; return a[7] },
  append() { let c = 0; for (let r = 0; r < 5000; r++) { const a = []; for (let i = 0; i < 1000; i++) a.push(i); c += a.length } return c },
  each() { const a = Array.from({ length: 1000 }, (_, i) => i + 1); let s = 0; for (let r = 0; r < 5000; r++) for (const v of a) s += v; return s },
  matrix() { const n = 160, a = [], b = []; for (let i = 0; i < n; i++) { a[i] = []; b[i] = []; for (let j = 0; j < n; j++) { a[i][j] = i + j * 0.5; b[i][j] = i - j } } let t = 0; for (let i = 0; i < n; i++) for (let j = 0; j < n; j++) { let s = 0; for (let k = 0; k < n; k++) s += a[i][k] * b[k][j]; t += s } return t },
  sieve: () => sieve(2000000),
  small_sieve() { let c = 0; for (let i = 0; i < 100; i++) c += sieve(20000); return c },
  record() { const p = { x: 1, y: 2, z: 3 }; let s = 0; for (let i = 0; i < 2000000; i++) { p.x = p.y + i; s += p.x + p.z } return s },
  strings() { const h = {}, k = []; for (let i = 0; i < 1000; i++) k.push("key" + i); for (let r = 0; r < 2000; r++) for (let i = 0; i < 1000; i++) h[k[i]] = i; return Object.keys(h).length },
  sparse() { const n = 20000, h = {}; for (let i = 0; i < n; i++) h[i * 1024] = i; let s = 0; for (let i = 0; i < n; i++) s += h[i * 1024]; return s },
  random() { const n = 300000, h = new Map(); let x = 1; for (let i = 0; i < n; i++) { x = Math.imul(x, 1103515245) + 12345 & 1073741823; h.set(x, i) } return h.size },
  both_keys() { const n = 300000, h = new Map([["name", 1]]); let next = 0; for (let i = 0; i < n; i++) { h.set(next++, i); if (i % 4 == 0) h.set("k" + i, i) } let s = 0; for (const [k, v] of h) s += v; return s } };
function fill(n) { const a = []; let x = 42; for (let i = 0; i < n; i++) { x = Math.imul(x, 1103515245) + 12345 & 0x7fffffff; a.push(x) } return a }
const branch = {
  ints() { let c = 0; for (let i = 0; i < 10000000; i++) { if (i < 5000000) c++; if (i >= 9000000) c++; if (i == 77) c++ } return c },
  logic() { let c = 0; for (let i = 0; i < 10000000; i++) if (i > 100 && i < 9000000 || i == 5) c++; return c },
  floats() { let c = 0, x = 0.0; while (x < 10000000) { if (x > 5e6) c++; x += 1.0 } return c },
  collatz() { let m = 0; for (let i = 1; i < 50000; i++) { let x = i, s = 0; while (x != 1) { x = x & 1 ? 3 * x + 1 : x >> 1; s++ } if (s > m) m = s } return m },
  strings() { let c = 0; const s = "abc"; for (let i = 0; i < 5000000; i++) if (s == "abd") c++; else c += 2; return c },
  bits() { let h = 1; for (let i = 0; i < 5000000; i++) h = ((h << 5) ^ (h >> 3) ^ i) & 0xffffff; return h },
  mixed() { let c = 0; const lim = 5e6; for (let i = 0; i < 10000000; i++) if (i < lim) c++; return c },
  largest() { const a = fill(1000); let m = 0; for (let r = 0; r < 10000; r++) for (let i = 0; i < 1000; i++) if (a[i] > m) m = a[i]; return m },
  insertion() { const n = 3000, a = fill(n); for (let i = 1; i < n; i++) { const x = a[i]; let j = i - 1; while (j >= 0 && a[j] > x) { a[j + 1] = a[j]; j-- } a[j + 1] = x } return a[0] } };
const strings = {
  same() { let c = 0; const s = "abc" + 1, t = s; for (let i = 0; i < 5000000; i++) if (s == t) c++; return c },
  element() { let c = 0; const a = { type: "user" }; for (let i = 0; i < 5000000; i++) if (a["type"] == "admin") c++; else c += 2; return c },
  choose() { let c = 0; const ops = ["add", "sub", "multiply", "div"]; for (let i = 0; i < 5000000; i++) { const o = ops[i & 3]; if (o == "add") c++; else if (o == "multiply") c += 2; else if (o == "sub") c += 3; else c += 4 } return c } };
const arith = {
  divide() { let s = 0; for (let i = 1; i <= 5000000; i++) s += i / 3; return s },
  exact() { let s = 0; for (let i = 0; i < 20000000; i += 4) s += i / 4; return s },
  scale() { let s = 0; for (let i = 0; i < 5000000; i++) s += i * 0.5 - 1; return s },
  square() { let s = 0; for (let i = 0; i < 5000000; i++) { const x = i * 0.001; s += x ** 2 + i ** 2 } return s },
  cube() { let s = 0; for (let i = 0; i < 5000000; i++) s += (i % 1000) ** 3; return s },
  mandel() { const n = 200; let t = 0; for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) { const cr = 2 * x / n - 1.5, ci = 2 * y / n - 1; let r = 0, i = 0, k = 0; while (k < 50 && r * r + i * i < 4) { const q = r * r - i * i + cr; i = 2 * r * i + ci; r = q; k++ } t += k } return t } };
const fibn = n => n < 2 ? n : fibn(n - 1) + fibn(n - 2);
class U { constructor() { this.x = 1.0; this.y = 2.0; this.z = 3.0 } sum() { return this.x + this.y + this.z } inc() { this.x += 1 } }
const sum = p => p.x + p.y + p.z, M = 2000000;
const types = {
  fields_array() { const p = new U; let s = 0; for (let i = 0; i < M; i++) { p.x = p.y + i; s += p.x + p.z } return s },
  call() { const p = new U; let s = 0; for (let i = 0; i < M; i++) s += sum(p); return s },
  method() { const p = new U; let s = 0; for (let i = 0; i < M; i++) s += p.sum(); return s },
  writer() { const p = new U; for (let i = 0; i < M; i++) p.inc(); return p.x },
  grid_array() { const a = []; for (let i = 0; i < 1000; i++) a.push({ x: 0.0, y: 0.0, z: 0.0 }); for (let r = 0; r < 2000; r++) for (let i = 0; i < 1000; i++) a[i].x = a[i].y + i; return a[999].x } };
const l = Array.from({ length: 1000 }, (_, i) => ({ x: i * 1.0, y: 2.0, w: 3.0, h: 4.0, kind: i % 2 ? "a" : "b", pos: { x: 1.0, y: 2.0 } })), area = p => p.w * p.h;
class Box { constructor(o) { Object.assign(this, o) } area() { return this.w * this.h } }
const boxes = l.map(o => new Box(o));
const names = {
  path() { let s = 0; for (let r = 0; r < 2000; r++) for (let i = 0; i < 1000; i++) s += l[i].x * l[i].w + l[i].y * l[i].h; return s },
  variable() { let s = 0; for (let r = 0; r < 2000; r++) for (let i = 0; i < 1000; i++) { const p = l[i]; s += p.x * p.w + p.y * p.h } return s },
  each() { let s = 0; for (let r = 0; r < 2000; r++) for (const p of l) s += p.x * p.w + p.y * p.h; return s },
  method() { let s = 0; for (let r = 0; r < 2000; r++) for (const p of boxes) s += p.area(); return s },
  nested() { let s = 0; for (let r = 0; r < 2000; r++) for (const p of l) { const q = p.pos; s += q.x * q.y + p.x } return s },
  filter() { let c = 0; for (let r = 0; r < 2000; r++) for (const p of l) if (p.x > 500 && p.kind == "a") c++; return c } };

// memory as C has it is a typed array here
const thousand = f => Array.from({ length: 1000 }, (_, i) => f(i));
const part = new Float64Array(4000), px = new Uint8Array(4000), body = new Float64Array(7000), num = new Float64Array(1000);
for (let i = 0; i < 1000; i++) { part[i * 4 + 2] = 1; part[i * 4 + 3] = 2; px.set([1, 2, 3, 4], i * 4); body.set([1, 2, 3, 1, 1, 1, 1], i * 7) }
const apart = thousand(() => ({ x: 0.0, y: 0.0, vx: 1.0, vy: 2.0, alive: 1 })), apx = thousand(() => ({ r: 1, g: 2, b: 3, a: 4 })), abody = thousand(() => ({ pos: { x: 1, y: 2, z: 3 }, vel: { x: 1, y: 1, z: 1 }, mass: 1 })), anum = thousand(() => 0);
const numbers = a => { for (let r = 0; r < 3000; r++) for (let i = 0; i < 1000; i++) a[i] += i; return a[999] };
const layout = {
  particles() { for (let r = 0; r < 2000; r++) for (let i = 0; i < 4000; i += 4) { part[i] += part[i + 2] * 0.01; part[i + 1] += part[i + 3] * 0.01; if (part[i] > 50) part[i] = 0 } return part[3996] + part[3997] },
  particles_array() { for (let r = 0; r < 2000; r++) for (let i = 0; i < 1000; i++) { const p = apart[i]; p.x += p.vx * 0.01; p.y += p.vy * 0.01; if (p.x > 50) p.x = 0.0 } return apart[999].x + apart[999].y },
  pixels() { let s = 0; for (let r = 0; r < 2000; r++) for (let i = 0; i < 1000; i++) { px[i * 4] = px[i * 4 + 1] + i % 100; s += px[i * 4] + px[i * 4 + 2] } return s },
  pixels_array() { let s = 0; for (let r = 0; r < 2000; r++) for (let i = 0; i < 1000; i++) { const p = apx[i]; p.r = p.g + i % 100; s += p.r + p.b } return s },
  bodies() { let e = 0; for (let r = 0; r < 2000; r++) for (let i = 0; i < 7000; i += 7) { body[i] += body[i + 3] * 0.5; e += body[i + 6] * body[i] } return e },
  bodies_array() { let e = 0; for (let r = 0; r < 2000; r++) for (let i = 0; i < 1000; i++) { const p = abody[i]; p.pos.x += p.vel.x * 0.5; e += p.mass * p.pos.x } return e },
  numbers: () => numbers(num), numbers_array: () => numbers(anum),
  create_array() { let s = 0; for (let i = 1; i <= M; i++) { const p = { x: i, y: 2, z: 3 }; s += p.x + p.y + p.z } return s },
  keep() { const n = 300000, a = new Float64Array(n * 3); for (let i = 0; i < n; i++) { a[i * 3] = i; a[i * 3 + 1] = 2; a[i * 3 + 2] = 3 } return n },
  keep_array() { const a = []; for (let i = 0; i < 300000; i++) a.push({ x: i, y: 2, z: 3 }); return a.length } };

// a struct cannot go or come by value
let c; const F = FFIType, open = () => c ??= dlopen(`build/ffi.${process.platform == "win32" ? "dll" : process.platform == "darwin" ? "dylib" : "so"}`, {
  tiny: { args: [F.i32], returns: F.i8 }, mix: { args: [F.i32, F.f64, F.f32, F.i64_fast, F.f64, F.f32, F.i32, F.f64, F.f64, F.f64, F.f64, F.f64, F.f64], returns: F.f64 },
  hidden_new: { args: [F.i32], returns: F.ptr }, hidden_get: { args: [F.ptr], returns: F.i32 }, hidden_free: { args: [F.ptr], returns: F.void }, move: { args: [F.ptr, F.f64, F.f64], returns: F.void },
  greet: { args: [F.cstring], returns: F.cstring }, total: { args: [F.ptr, F.i32], returns: F.f64 } }).symbols;
const points = new Float64Array(2000), apoints = thousand(i => ({ x: i, y: 1 }));
const ffi = {
  int() { open(); let s = 0; for (let i = 0; i < 2000000; i++) s += c.tiny(i); return s },
  many() { open(); let s = 0; for (let i = 0; i < 1000000; i++) s += c.mix(1, 2, 3, i, 5, 6, 7, 8, 9, 10, 11, 12, 13); return s },
  handle() { open(); const h = c.hidden_new(3); let s = 0; for (let i = 0; i < 2000000; i++) s += c.hidden_get(h); c.hidden_free(h); return s },
  struct_ref() { open(); const p = new Float64Array(2); for (let i = 0; i < 1000000; i++) c.move(p, 1, 2); return p[0] + p[1] },
  string_out() { open(); const you = Buffer.from("you\0"); let s = 0; for (let i = 0; i < 300000; i++) s += String(c.greet(you)).length; return s },
  list() { open(); for (let i = 0; i < 1000; i++) { points[i * 2] = i; points[i * 2 + 1] = 1 } let s = 0; for (let i = 0; i < 10000; i++) s += c.total(points, 1000); return s },
  list_array() { open(); let s = 0; for (let i = 0; i < 1000; i++) { const p = new Float64Array(2000); for (let j = 0; j < 1000; j++) { p[j * 2] = apoints[j].x; p[j * 2 + 1] = apoints[j].y } s += c.total(p, 1000) } return s } };

const nop = async () => {}, turns = async k => { for (let i = 0; i < k; i++) await null }, nap = () => new Promise(r => setTimeout(r, 10));
const together = async (n, k) => { const a = []; for (let i = 0; i < n; i++) a.push(turns(k)); await Promise.all(a); return n * k };
const async_ = {
  async spawn() { for (let i = 0; i < 200000; i++) await nop(); return 200000 },
  many: () => together(10000, 1), switch: () => together(2, 200000), crowd: () => together(1000, 400),
  async sleep() { const a = []; for (let i = 0; i < 10000; i++) a.push(nap()); await Promise.all(a); return 10000 } };

const lib = () => {
  const people = Array.from({ length: 5000 }, (_, i) => ({ id: i, name: "name " + i, price: i + 0.5, tags: ["one", "two", "three"], ok: i % 2 == 0 })), json = JSON.stringify(people);
  let text = ""; for (let i = 0; i < 20000; i++) text += "user" + i + "@example.com did " + i * 7 % 1000 + " things at 12:30:45\n";
  const long = text.repeat(8), nums = fill(200000), keys = nums.slice(0, 100000).map(x => "k" + x), packed = Bun.gzipSync(text, { level: 6 }), bytes = new TextDecoder(); let db;
  return {
    json_encode: () => JSON.stringify(people).length, json_decode: () => JSON.parse(json).length,
    sort: () => nums.slice().sort((a, b) => a - b)[1000], sort_text: () => keys.slice().sort()[1000].length,
    match: () => text.match(/(\w+)@(\w+)\.com/g).length, match_replace: () => text.replace(/\d+/g, "#").length, replace: () => text.replaceAll("example", "sample").length, split: () => text.split("\n").join("\r\n").length,
    sha256: () => parseInt(new Bun.CryptoHasher("sha256").update(long).digest("hex").slice(0, 8), 16), gzip: () => Bun.gzipSync(text, { level: 6 }).length > 1000 ? 1 : 0, gunzip: () => bytes.decode(Bun.gunzipSync(packed)).length,
    sqlite_insert() { db = new Database(":memory:"); db.run("CREATE TABLE t (id INTEGER PRIMARY KEY, name TEXT, n INTEGER)"); const q = db.prepare("INSERT INTO t VALUES (?, ?, ?)"); db.run("BEGIN"); for (let i = 0; i < 100000; i++) q.run(i, "name " + i, i * 2); db.run("COMMIT"); return 100000 },
    sqlite_select() { const q = db.prepare("SELECT name, n FROM t WHERE id = ?"); let s = 0; for (let i = 0; i < 50000; i++) s += q.get(i).n; return s },
    sqlite_scan() { let s = 0; for (const r of db.query("SELECT id, name, n FROM t").all()) s += r.n; return s } } };

function web(port, threads, seconds, pem) { // one thread: on Windows and macOS Bun cannot share a port among more
  const big = "0123456789abcdef".repeat(6400), key = fs.readFileSync(pem, "utf8");
  const page = { hostname: "127.0.0.1", fetch(q, server) {
    const u = new URL(q.url);
    switch (u.pathname) { case "/": return new Response("hello"); case "/json": return Response.json({ id: 1, name: u.searchParams.get("name"), list: [1, 2, 3] }); case "/big": return new Response(big); case "/ws": if (server.upgrade(q)) return }
    return new Response("", { status: 404 }) }, websocket: { message(w, m) { w.send(m) } } };
  Bun.serve({ ...page, port }); Bun.serve({ ...page, port: port + 1, http2: true, tls: { cert: key, key } });
  setTimeout(() => process.exit(), seconds * 1000) }

const all = { mix, array, branch, strings, arith, fib: { fib: () => fibn(32) }, types, names, layout, ffi, async: async_, lib };
if (groups != "web") for (const g of groups.split(" ")) { if (g == "ffi" && process.env.BUN_JSC_useJIT === "0") continue; // it needs the compiler
  const list = g == "lib" ? lib() : all[g]; for (const k in list) for (let q = 0; q < times; q++) { const t = performance.now(), r = await list[k](), e = performance.now(); console.log(`${g}.${k} ${Math.round((e - t) * 1000)} ${Number(r).toExponential(5)}`) } }
