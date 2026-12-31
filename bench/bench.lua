-- The programs of `task bench` for LuaJIT: see bench.ph. The library groups are missing: Lua has none
local ffi, bit = require "ffi", require "bit"
local band, bxor, shl, shr = bit.band, bit.bxor, bit.lshift, bit.arshift
local order, F = {}, {}
local function P(name, f) order[#order + 1] = name; F[name] = f end

P("mix.loop", function() local s=0 for i=0,19999999 do s=s+i%7 end return s end)
local function sieve(n) local a={} for i=0,n do a[#a+1]=true end local i=2 while i*i<=n do if a[i+1] then for j=i*i,n,i do a[j+1]=false end end i=i+1 end local c=0 for i=2,n do if a[i+1] then c=c+1 end end return c end
P("mix.sieve", function() return sieve(2000000) end)
P("mix.hash", function() local h={} for i=0,999999 do local k="k"..(i%1000) h[k]=(h[k] or 0)+i end local s=0 for k,v in pairs(h) do s=s+v end return s end)
P("mix.text", function() local b=require"string.buffer".new() for i=1,3000000 do b:put("ab") end return #b:tostring() end)

P("array.read", function() local a={} for i=1,1000 do a[i]=i-1 end local s=0 for r=1,5000 do for i=1,1000 do s=s+a[i] end end return s end)
P("array.write", function() local a={} for i=1,1000 do a[i]=i-1 end for r=1,5000 do for i=1,1000 do a[i]=a[i]+1 end end return a[8] end)
P("array.append", function() local c=0 for r=1,5000 do local a={} for i=0,999 do a[#a+1]=i end c=c+#a end return c end)
P("array.each", function() local a={} for i=1,1000 do a[i]=i end local s=0 for r=1,5000 do for _,v in ipairs(a) do s=s+v end end return s end)
P("array.matrix", function() local n=160 local a,b={},{} for i=0,n-1 do a[i+1]={} b[i+1]={} for j=0,n-1 do a[i+1][j+1]=i+j*0.5 b[i+1][j+1]=i-j end end local t=0 for i=1,n do for j=1,n do local s=0 for k=1,n do s=s+a[i][k]*b[k][j] end t=t+s end end return t end)
P("array.sieve", function() return sieve(2000000) end)
P("array.small_sieve", function() local c=0 for i=1,100 do c=c+sieve(20000) end return c end)
P("array.record", function() local p={x=1,y=2,z=3} local s=0 for i=0,1999999 do p.x=p.y+i s=s+p.x+p.z end return s end)
P("array.strings", function() local k={} for i=0,999 do k[i+1]="key"..i end local h={} for r=1,2000 do for i=1,1000 do h[k[i]]=i end end local c=0 for _ in pairs(h) do c=c+1 end return c end)
P("array.sparse", function() local n=20000 local h={} for i=0,n-1 do h[i*1024]=i end local s=0 for i=0,n-1 do s=s+h[i*1024] end return s end)
P("array.random", function() local h={} local x=1ULL local c=0 for i=0,299999 do x=band(x*1103515245ULL+12345ULL,1073741823ULL) local k=tonumber(x) if h[k]==nil then c=c+1 end h[k]=i end return c end)
P("array.both_keys", function() local h={name=1} local n=0 for i=0,299999 do n=n+1 h[n]=i if i%4==0 then h["k"..i]=i end end local s=0 for k,v in pairs(h) do s=s+v end return s end)

P("branch.ints", function() local c=0 for i=0,9999999 do if i<5000000 then c=c+1 end if i>=9000000 then c=c+1 end if i==77 then c=c+1 end end return c end)
P("branch.logic", function() local c=0 for i=0,9999999 do if i>100 and i<9000000 or i==5 then c=c+1 end end return c end)
P("branch.floats", function() local c,x=0,0.0 while x<10000000 do if x>5e6 then c=c+1 end x=x+1.0 end return c end)
P("branch.collatz", function() local m=0 for i=1,49999 do local x,s=i,0 while x~=1 do if band(x,1)~=0 then x=3*x+1 else x=shr(x,1) end s=s+1 end if s>m then m=s end end return m end)
P("branch.strings", function() local c,s=0,"abc" for i=1,5000000 do if s=="abd" then c=c+1 else c=c+2 end end return c end)
P("branch.bits", function() local h=1 for i=0,4999999 do h=band(bxor(shl(h,5),shr(h,3),i),0xffffff) end return h end)
P("branch.mixed", function() local c,l=0,5e6 for i=0,9999999 do if i<l then c=c+1 end end return c end)
local function fill(n) local x,a=42,{} for i=1,n do x=tonumber((x*1103515245ULL+12345ULL)%2147483648ULL) a[i]=x end return a end
P("branch.largest", function() local a,m=fill(1000),0 for r=1,10000 do for i=1,1000 do if a[i]>m then m=a[i] end end end return m end)
P("branch.insertion", function() local n=3000 local a=fill(n) for i=2,n do local x,j=a[i],i-1 while j>=1 and a[j]>x do a[j+1]=a[j] j=j-1 end a[j+1]=x end return a[1] end)

P("strings.same", function() local c,s=0,"abc"..1 local t=s for i=1,5000000 do if s==t then c=c+1 end end return c end)
P("strings.element", function() local c,a=0,{type="user"} for i=1,5000000 do if a.type=="admin" then c=c+1 else c=c+2 end end return c end)
P("strings.choose", function() local c,ops=0,{[0]="add","sub","multiply","div"} for i=0,4999999 do local o=ops[band(i,3)] if o=="add" then c=c+1 elseif o=="multiply" then c=c+2 elseif o=="sub" then c=c+3 else c=c+4 end end return c end)

P("arith.divide", function() local s=0 for i=1,5000000 do s=s+i/3 end return s end)
P("arith.exact", function() local s=0 for i=0,19999999,4 do s=s+i/4 end return s end)
P("arith.scale", function() local s=0 for i=0,4999999 do s=s+i*0.5-1 end return s end)
P("arith.square", function() local s=0 for i=0,4999999 do local x=i*0.001 s=s+x^2+i^2 end return s end)
P("arith.cube", function() local s=0 for i=0,4999999 do s=s+(i%1000)^3 end return s end)
P("arith.mandel", function() local n,t=200,0 for y=0,n-1 do for x=0,n-1 do local cr,ci,r,i,k=2*x/n-1.5,2*y/n-1,0,0,0 while k<50 and r*r+i*i<4 do local q=r*r-i*i+cr i=2*r*i+ci r=q k=k+1 end t=t+k end end return t end)

local function fib(n) if n<2 then return n end return fib(n-1)+fib(n-2) end
P("fib.fib", function() return fib(32) end)

local function sum(p) return p.x+p.y+p.z end
local M={} M.__index=M function M:sum() return self.x+self.y+self.z end function M:inc() self.x=self.x+1 end
P("types.fields_array", function() local p,s={x=1,y=2,z=3},0 for i=0,1999999 do p.x=p.y+i s=s+p.x+p.z end return s end)
P("types.call", function() local p,s={x=1,y=2,z=3},0 for i=1,2000000 do s=s+sum(p) end return s end)
P("types.method", function() local p,s=setmetatable({x=1,y=2,z=3},M),0 for i=1,2000000 do s=s+p:sum() end return s end)
P("types.writer", function() local p=setmetatable({x=1,y=2,z=3},M) for i=1,2000000 do p:inc() end return p.x end)
P("types.grid_array", function() local a={} for i=0,999 do a[i]={x=0,y=0,z=0} end for r=1,2000 do for i=0,999 do a[i].x=a[i].y+i end end return a[999].x end)

local l={} local function area(t) return t.w*t.h end
for i=0,999 do l[i+1]={x=i*1.0,y=2.0,w=3.0,h=4.0,kind=i%2==1 and "a" or "b",pos={x=1.0,y=2.0},area=area} end
P("names.path", function() local s=0 for r=1,2000 do for i=1,1000 do s=s+l[i].x*l[i].w+l[i].y*l[i].h end end return s end)
P("names.variable", function() local s=0 for r=1,2000 do for i=1,1000 do local p=l[i]; s=s+p.x*p.w+p.y*p.h end end return s end)
P("names.each", function() local s=0 for r=1,2000 do for _,p in ipairs(l) do s=s+p.x*p.w+p.y*p.h end end return s end)
P("names.method", function() local s=0 for r=1,2000 do for _,p in ipairs(l) do s=s+p:area() end end return s end)
P("names.nested", function() local s=0 for r=1,2000 do for _,p in ipairs(l) do local q=p.pos; s=s+q.x*q.y+p.x end end return s end)
P("names.filter", function() local c=0 for r=1,2000 do for _,p in ipairs(l) do if p.x>500 and p.kind=="a" then c=c+1 end end end return c end)

ffi.cdef[[ typedef struct { double x, y, vx, vy; int alive; } Part; typedef struct { double x, y, z; } V3; typedef struct { uint8_t r, g, b, a; } Px; typedef struct { V3 pos, vel; double mass; } Body; ]]
local function particles(l) for r=1,2000 do for i=0,999 do local p=l[i] p.x=p.x+p.vx*0.01 p.y=p.y+p.vy*0.01 if p.x>50 then p.x=0 end end end return l[999].x+l[999].y end
local function pixels(l) local s=0 for r=1,2000 do for i=0,999 do local p=l[i] p.r=p.g+i%100 s=s+p.r+p.b end end return s end
local function bodies(l) local e=0 for r=1,2000 do for i=0,999 do local p=l[i] p.pos.x=p.pos.x+p.vel.x*0.5 e=e+p.mass*p.pos.x end end return e end
local function numbers(l) for r=1,3000 do for i=0,999 do l[i]=l[i]+i end end return l[999] end
local function list(f) local t={} for i=0,999 do t[i]=f(i) end return t end
local part, px, body, num = ffi.new("Part[1000]"), ffi.new("Px[1000]"), ffi.new("Body[1000]"), ffi.new("double[1000]")
for i=0,999 do part[i].vx=1 part[i].vy=2 part[i].alive=1 px[i]={1,2,3,4} body[i]={{1,2,3},{1,1,1},1} end
local apart, apx, abody, anum = list(function() return {x=0,y=0,vx=1,vy=2,alive=1} end), list(function() return {r=1,g=2,b=3,a=4} end), list(function() return {pos={x=1,y=2,z=3},vel={x=1,y=1,z=1},mass=1} end), list(function() return 0 end)
P("layout.particles", function() return particles(part) end)
P("layout.particles_array", function() return particles(apart) end)
P("layout.pixels", function() return pixels(px) end)
P("layout.pixels_array", function() return pixels(apx) end)
P("layout.bodies", function() return bodies(body) end)
P("layout.bodies_array", function() return bodies(abody) end)
P("layout.numbers", function() return numbers(num) end)
P("layout.numbers_array", function() return numbers(anum) end)
local V3=ffi.typeof("V3")
P("layout.create", function() local s=0 for i=1,2000000 do local p=V3(i,2,3) s=s+p.x+p.y+p.z end return s end)
P("layout.create_array", function() local s=0 for i=1,2000000 do local p={x=i,y=2,z=3} s=s+p.x+p.y+p.z end return s end)
P("layout.keep", function() local n=300000 local l=ffi.new("V3[?]",n) for i=0,n-1 do l[i].x=i l[i].y=2 l[i].z=3 end return n end)
P("layout.keep_array", function() local l={} for i=0,299999 do l[#l+1]={x=i,y=2,z=3} end return #l end)

local ok, c = pcall(ffi.load, "build/ffi." .. (ffi.os == "Windows" and "dll" or ffi.os == "OSX" and "dylib" or "so"))
if not ok then ok, c = pcall(ffi.load, "./build/ffi." .. (ffi.os == "OSX" and "dylib" or "so")) end
ffi.cdef[[ typedef struct Point { double x, y; } Point; typedef struct Hidden Hidden; int8_t tiny(int x);
double mix(int a, double b, float c, int64_t d, double e, float f, int g, double h, double i, double j, double k, double l, double m);
Hidden *hidden_new(int v); int hidden_get(const Hidden *h); void hidden_free(Hidden *h); void move(Point *p, double dx, double dy); Point middle(Point a, Point b);
const char *greet(const char *name); double total(const Point *p, int n); ]]
P("ffi.int", function() local s=0 for i=0,1999999 do s=s+c.tiny(i) end return s end)
P("ffi.many", function() local s=0 for i=0,999999 do s=s+c.mix(1,2,3,i,5,6,7,8,9,10,11,12,13) end return s end)
P("ffi.handle", function() local h=c.hidden_new(3) local s=0 for i=1,2000000 do s=s+c.hidden_get(h) end c.hidden_free(h) return s end)
P("ffi.struct_ref", function() local p=ffi.new("Point") for i=1,1000000 do c.move(p,1,2) end return p.x+p.y end)
P("ffi.struct_value", function() local p=ffi.new("Point",1,2) local s=0 for i=1,500000 do s=s+c.middle(p,p).x end return s end)
P("ffi.string_out", function() local s=0 for i=1,300000 do s=s+#ffi.string(c.greet("you")) end return s end)
P("ffi.list", function() local l=ffi.new("Point[1000]") for i=0,999 do l[i].x=i l[i].y=1 end local s=0 for i=1,10000 do s=s+c.total(l,1000) end return s end)
P("ffi.list_array", function() local l={} for i=0,999 do l[i+1]={x=i,y=1} end local s=0 for i=1,1000 do s=s+c.total(ffi.new("Point[1000]",l),1000) end return s end)

-- coroutines, without a loop that looks at events: Lua leaves that to the program
local create, resume, yield = coroutine.create, coroutine.resume, coroutine.yield
local function turns(k) for i=1,k do yield() end end
local function all(n,k) local a={} for i=1,n do a[i]=create(turns) resume(a[i],k) end for r=1,k do for i=1,n do resume(a[i]) end end return n*k end
P("async.spawn", function() for i=1,200000 do resume(create(function() end)) end return 200000 end)
P("async.many", function() return all(10000,1) end)
P("async.switch", function() return all(2,200000) end)
P("async.crowd", function() return all(1000,400) end)

-- os.clock counts milliseconds on Windows
local at, clock = ffi.new "int64_t[2]"
if ffi.os == "Windows" then ffi.cdef "int QueryPerformanceCounter(int64_t *); int QueryPerformanceFrequency(int64_t *);" ffi.C.QueryPerformanceFrequency(at) local f = tonumber(at[0]) clock = function() ffi.C.QueryPerformanceCounter(at) return tonumber(at[0]) / f end
else ffi.cdef "int clock_gettime(int, int64_t *);" clock = function() ffi.C.clock_gettime(ffi.os == "OSX" and 6 or 1, at) return tonumber(at[0]) + tonumber(at[1]) / 1e9 end end
for _, name in ipairs(order) do if (" " .. arg[1] .. " "):find(" " .. name:match("^%w+") .. " ") then for k = 1, tonumber(arg[2]) do
  local t = clock() local r = F[name]() t = clock() - t
  print(("%s %d %s"):format(name, t * 1e6 + 0.5, (("%.5e"):format(tonumber(r)):gsub("e([+-])0(%d)$", "e%1%2")))) end end end
