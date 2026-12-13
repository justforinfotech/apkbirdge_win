#include "engine.hpp"
#include "approved_fixtures.hpp"
#include "sha256.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <charconv>
#include <sstream>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace std::string_view_literals;
namespace p0 { namespace {
[[noreturn]] void fail(const std::string& reason) { throw std::runtime_error(reason); }
void need(bool yes, const char* why) { if (!yes) fail(why); }

struct Data {
    std::vector<uint8_t> bytes;
    void bounds(size_t offset, size_t n) const {
        need(offset <= bytes.size() && n <= bytes.size()-offset, "parse error: byte range");
    }
    uint8_t u8(size_t offset) const { bounds(offset,1); return bytes[offset]; }
    uint16_t u16(size_t p) const { bounds(p,2); return uint16_t(bytes[p] | (uint16_t(bytes[p+1])<<8)); }
    uint32_t u32(size_t p) const { bounds(p,4); return u16(p) | (uint32_t(u16(p+2))<<16); }
    bool has(size_t p, std::string_view s) const {
        bounds(p,s.size());
        return std::equal(s.begin(),s.end(),bytes.begin()+p);
    }
    uint32_t leb(size_t& p) const {
        uint32_t v=0;
        for (unsigned shift=0; shift<=28; shift+=7) {
            const auto b=u8(p++);
            need(shift<28 || b<=15,"parse error: ULEB128 overflow");
            v |= uint32_t(b&127)<<shift;
            if (!(b&128)) return v;
        }
        fail("parse error: ULEB128 termination");
    }
};

int64_t number(std::string_view field,int64_t lo,int64_t hi,int base=10) {
    int64_t out=0;
    auto [p,error]=std::from_chars(field.data(),field.data()+field.size(),out,base);
    need(error==std::errc{} && p==field.data()+field.size() && out>=lo && out<=hi,"invalid scoreboard number");
    return out;
}
uint32_t color(const std::string& s) {
    need(s.size()==7 && s.front()=='#',"invalid scoreboard color");
    return uint32_t(number(std::string_view(s).substr(1),0,0xffffff,16));
}
Board read_board(const std::string& data) {
    need(!data.empty() && data.size()<4096,"invalid scoreboard resource size");
    std::istringstream file(data);
    const auto split=[](const std::string& line) {
        std::vector<std::string> sections;
        size_t p=0;
        while (true) {
            const auto next=line.find('|',p);
            sections.push_back(line.substr(p,next==std::string::npos ? next : next-p));
            if (next==std::string::npos) return sections;
            p=next+1;
        }
    };
    const auto text=[](const std::string& field) {
        need(!field.empty() && field.size()<=40 && std::all_of(field.begin(),field.end(),
            [](unsigned char ch){return ch>=32 && ch<127;}),"invalid scoreboard label");
        return field;
    };
    std::string line;
    std::getline(file,line);
    auto h=split(line);
    need(h.size()==5 && h[0]=="board","invalid scoreboard header");
    Board board{text(h[1]),color(h[2]),int(number(h[3],8,48)),int(number(h[4],8,40)),{}};
    while (std::getline(file,line)) {
        auto f=split(line);
        if (f[0]=="match") {
            need(f.size()==2 && board.panels.empty() && !board.rounds,"invalid match rule");
            board.rounds=int(number(f[1],1,5));
        } else if (f[0]=="panel") {
            need(f.size()==6 && board.panels.size()<3,"invalid scoreboard panel");
            board.panels.push_back({text(f[1]),color(f[2]),color(f[3]),int(number(f[4],16,56)),
                                   int32_t(number(f[5],-1000,1000)),{}});
        } else {
            need(f[0]=="control" && f.size()==3 && !board.panels.empty() && board.panels.back().actions.size()<3,
                "invalid scoreboard control");
            board.panels.back().actions.push_back({text(f[1]),int32_t(number(f[2],-100,100))});
        }
    }
    need(!board.panels.empty() && std::all_of(board.panels.begin(),board.panels.end(),
         [](const Panel& p){return !p.actions.empty();}),"scoreboard has no actionable panels");
    need(!board.rounds || board.panels.size()==2,"matches require two teams");
    return board;
}

struct Input { Data dex; std::string launcher; std::optional<Board> board; };
Input load(const std::filesystem::path& path) {
    constexpr size_t cap=1024*1024;
    std::ifstream f(path,std::ios::binary | std::ios::ate);
    need(bool(f),"cannot open fixture APK");
    const auto len=f.tellg();
    need(len>0 && len<=static_cast<std::streamoff>(cap),"unapproved APK size");
    Data apk{std::vector<uint8_t>(static_cast<size_t>(len))};
    f.seekg(0);
    need(bool(f.read(reinterpret_cast<char*>(apk.bytes.data()),len)),"cannot read fixture APK");
    auto dig=sha256(apk.bytes);
    auto it=std::find_if(std::begin(kApprovedFixtures),std::end(kApprovedFixtures),
                         [&](const auto& row) { return row.sha256==dig; });
    need(it!=std::end(kApprovedFixtures),"unapproved APK SHA-256");
    // The build places an uncompressed classes.dex first. Read it
    // from the same bytes admitted above. No generic ZIP decompressor or extraction.
    need(apk.u32(0)==0x04034b50 && !apk.u16(6) && !apk.u16(8),"parse error: expected stored DEX entry");
    auto n=apk.u32(18);
    need(n==apk.u32(22) && apk.u16(26)==11 && apk.has(30,"classes.dex"),"parse error: DEX entry name or size");
    size_t start=41u+apk.u16(28);
    apk.bounds(start,n);
    std::optional<Board> board;
    // After hash admission, scan local headers for the one documented, stored raw resource.
    // Stop at the APK Signing Block or central directory. This never extracts files.
    size_t p=start+n;
    while (p<=apk.bytes.size()-4 && apk.u32(p)==0x04034b50) {
        apk.bounds(p,30);
        const size_t length=apk.u16(p+26), body=p+30+length+apk.u16(p+28), size=apk.u32(p+18);
        apk.bounds(p+30,length);
        apk.bounds(body,size);
        need(!(apk.u16(p+6)&8),"unexpected fixture ZIP data descriptor");
        if (length==17 && apk.has(p+30,"res/raw/board.txt")) {
            need(!board && apk.u16(p+8)==0 && size==apk.u32(p+22) && size<4096,"invalid scoreboard entry");
            board=read_board(std::string(apk.bytes.begin()+body,apk.bytes.begin()+body+size));
        }
        p=body+size;
    }
    return {{std::vector<uint8_t>(apk.bytes.begin()+start,apk.bytes.begin()+start+n)},std::string(it->launcher),std::move(board)};
}

struct Method { std::string owner, name, sig; size_t code=0; };
struct Field { std::string owner, type, name; };
struct Dex {
    Data data;
    std::vector<std::string> strings, types;
    std::vector<Method> methods;
    std::vector<Field> fields;
    explicit Dex(Data d) : data(std::move(d)) {
        const auto& b=data;
        need(b.has(0,"dex\n035\0"sv) && b.u32(32)==b.bytes.size() && b.u32(36)==112 && b.u32(40)==0x12345678,
             "parse error: expected DEX 035 little endian");
        const auto table = [&](size_t p, size_t stride, auto use) {
            auto n=b.u32(p); size_t o=b.u32(p+4);
            need(n<=4096,"parse error: table too large for P0");
            b.bounds(o,n*stride);
            for (size_t i=0; i<n; ++i) use(o+i*stride);
        };
        table(56,4,[&](size_t p) {
            size_t o=b.u32(p); auto n=b.leb(o); b.bounds(o,size_t(n)+1);
            need(n<=1024 && b.u8(o+n)==0,"parse error: expected ASCII string");
            std::string s;
            for (size_t i=0; i<n; ++i) {
                auto ch=b.u8(o+i); need(ch>0 && ch<128,"parse error: expected ASCII string"); s+=char(ch);
            }
            strings.push_back(std::move(s));
        });
        table(64,4,[&](size_t p) { types.push_back(strings.at(b.u32(p))); });
        std::vector<std::string> protos;
        table(72,12,[&](size_t p) {
            std::string sig="(";
            size_t args=b.u32(p+8);
            if (args) {
                auto n=b.u32(args); need(n<=32,"parse error: too many parameters");
                for (size_t i=0;i<n;++i) sig+=types.at(b.u16(args+4+i*2));
            }
            protos.push_back(sig+")"+types.at(b.u32(p+4)));
        });
        table(80,8,[&](size_t p) {
            fields.push_back({types.at(b.u16(p)),types.at(b.u16(p+2)),strings.at(b.u32(p+4))});
        });
        table(88,8,[&](size_t p) {
            methods.push_back({types.at(b.u16(p)),strings.at(b.u32(p+4)),protos.at(b.u16(p+2))});
        });
        table(96,32,[&](size_t p) {
            const auto& owner=types.at(b.u32(p));
            size_t o=b.u32(p+24);
            if (!o) return;
            auto s=b.leb(o), i=b.leb(o), direct=b.leb(o), virt=b.leb(o);
            need(s<=fields.size() && i<=fields.size() && direct<=methods.size() && virt<=methods.size(),
                 "parse error: class member count");
            for (size_t j=0; j<size_t(s)+i; ++j) { b.leb(o); b.leb(o); }
            for (auto count : {direct,virt}) {
                size_t id=0;
                for (size_t j=0;j<count;++j) {
                    id+=b.leb(o); b.leb(o); auto off=b.leb(o);
                    auto& m=methods.at(id);
                    need(m.owner==owner && !m.code,"parse error: class method");
                    if (off) b.bounds(off,16);
                    m.code=off;
                }
            }
        });
    }
    const Method& entry(const std::string& owner, std::string_view name, std::string_view sig) const {
        for (const auto& m:methods)
            if (m.owner==owner && m.name==name && m.sig==sig && m.code) return m;
        fail("parse error: missing DEX entry " + owner + "->" + std::string(name));
    }
};

constexpr auto activity="Landroid/app/Activity;"sv;
constexpr auto layout="Landroid/widget/LinearLayout;"sv;
constexpr auto text_view="Landroid/widget/TextView;"sv;
constexpr auto button="Landroid/widget/Button;"sv;
constexpr auto as_view="(Landroid/view/View;)V"sv;
constexpr auto as_context="(Landroid/content/Context;)V"sv;
constexpr auto as_bundle="(Landroid/os/Bundle;)V"sv;
constexpr auto as_text="(Ljava/lang/CharSequence;)V"sv;
struct Ref { size_t id; };
using Value=std::variant<std::monostate,int32_t,Ref,std::string>;
struct Object {
    std::string type;
    std::map<size_t,Value> fields;
    std::string text;
    std::vector<Ref> children;
    Ref callback{0};
    bool vertical=false, styled=false;
    BoxStyle style;
};
} // namespace

struct Engine::Impl {
    Dex dex;
    std::string launcher;
    std::vector<Object> heap;
    Ref root{0}, label{0}, push{0};
    std::optional<Board> scoreboard;
    const Method* score_callback=nullptr;
    const Method* match_score=nullptr;
    const Method* match_winner=nullptr;
    explicit Impl(Input input) : dex(std::move(input.dex)), launcher(std::move(input.launcher)), scoreboard(std::move(input.board)) {
        if (scoreboard) {
            score_callback=&dex.entry("Lorg/apkbridge/fixture/ScoreMath;","apply","(II)I");
            if (scoreboard->rounds) {
                match_score=&dex.entry("Lorg/apkbridge/fixture/ScoreMath;","activeScore","(IIII)I");
                match_winner=&dex.entry("Lorg/apkbridge/fixture/ScoreMath;","winner","(II)I");
            }
            return;
        }
        auto app=allocate(launcher);
        run(dex.entry(launcher,"<init>","()V"),{app},0);
        run(dex.entry(launcher,"onCreate",as_bundle),{app,Value{}},0);
        need(root.id && label.id && push.id && object(push).callback.id,"fixture did not mount a label and button listener");
    }
    Ref allocate(std::string_view type) {
        need(heap.size()<32,"fixture object limit");
        Object o{}; o.type=type; heap.push_back(std::move(o)); return {heap.size()};
    }
    Object& object(Ref r) { need(r.id && r.id<=heap.size(),"invalid fixture reference"); return heap[r.id-1]; }
    Object& object(const Value& v) { return object(std::get<Ref>(v)); }
    void clicked() {
        const auto listener=object(push).callback;
        run(dex.entry(object(listener).type,"onClick",as_view),{listener,push},0);
    }
    Value bridge(uint8_t op, const Method& m, const std::vector<Value>& a) {
        const auto is=[&](uint8_t invoke,std::string_view owner,std::string_view name,std::string_view sig,size_t n) {
            return op==invoke && m.owner==owner && m.name==name && m.sig==sig && a.size()==n;
        };
        if (is(0x70,activity,"<init>","()V",1)) {
            need(object(a[0]).type==launcher,"expected fixture Activity");
        } else if (is(0x6f,activity,"onCreate",as_bundle,2)) {
            need(object(a[0]).type==launcher && std::holds_alternative<std::monostate>(a[1]),"expected null Bundle");
        } else if ((m.owner==layout || m.owner==text_view || m.owner==button) && is(0x70,m.owner,"<init>",as_context,2)) {
            need(object(a[0]).type==m.owner && object(a[1]).type==launcher,"expected fixture view constructor");
        } else if (is(0x6e,layout,"setOrientation","(I)V",2)) {
            auto& o=object(a[0]); need(o.type==layout && std::get<int32_t>(a[1])==1,"only a vertical fixture layout is supported"); o.vertical=true;
        } else if ((m.owner==text_view || m.owner==button) && is(0x6e,m.owner,"setText",as_text,2)) {
            auto& o=object(a[0]); need(o.type==m.owner,"wrong text receiver"); o.text=std::get<std::string>(a[1]);
        } else if (is(0x6e,layout,"setPadding","(IIII)V",5)) {
            auto& o=object(a[0]);
            need(o.type==layout,"wrong padding receiver");
            for (size_t i=1;i<5;++i)
                need(std::get<int32_t>(a[i])>=0 && std::get<int32_t>(a[i])<=80,"unsupported padding");
            o.style.left=std::get<int32_t>(a[1]); o.style.top=std::get<int32_t>(a[2]);
            o.style.right=std::get<int32_t>(a[3]); o.style.bottom=std::get<int32_t>(a[4]);
            o.styled=true;
        } else if (is(0x6e,m.owner,"setBackgroundColor","(I)V",2) && (m.owner==layout || m.owner==button)) {
            auto& o=object(a[0]); need(o.type==m.owner,"wrong background receiver");
            o.style.background=uint32_t(std::get<int32_t>(a[1]));
            need((o.style.background>>24)==255,"only opaque colors are supported"); o.styled=true;
        } else if ((m.owner==text_view || m.owner==button) && op==0x6e && a.size()==2 &&
                   ((m.name=="setTextSize" && m.sig=="(F)V") || (m.sig=="(I)V" &&
                    (m.name=="setTextColor" || m.name=="setMinimumHeight" || m.name=="setGravity")))) {
            auto& o=object(a[0]); need(o.type==m.owner,"wrong style receiver");
            const auto value=std::get<int32_t>(a[1]);
            if (m.name=="setTextColor") {
                o.style.foreground=uint32_t(value);
                need((o.style.foreground>>24)==255,"only opaque colors are supported");
            } else if (m.name=="setTextSize") {
                const float pixels=std::bit_cast<float>(value);
                need(std::isfinite(pixels) && pixels>=8 && pixels<=96,"unsupported text scale");
                o.style.text_size=pixels;
            } else if (m.name=="setMinimumHeight") {
                need(value>=24 && value<=260,"unsupported minimum height"); o.style.height=value;
            } else {
                need(value==3 || value==17,"unsupported alignment"); o.style.gravity=value;
            }
            o.styled=true;
        } else if (is(0x6e,layout,"addView",as_view,2)) {
            auto& o=object(a[0]); auto& child=object(a[1]);
            need(o.type==layout && (child.type==text_view || child.type==button) && o.children.size()<2,"unsupported layout child");
            o.children.push_back(std::get<Ref>(a[1]));
        } else if (is(0x6e,button,"setOnClickListener","(Landroid/view/View$OnClickListener;)V",2)) {
            auto& o=object(a[0]); need(o.type==button && object(a[1]).type==launcher,"wrong listener type"); o.callback=std::get<Ref>(a[1]);
        } else if (is(0x6e,launcher,"setContentView",as_view,2) || is(0x6e,activity,"setContentView",as_view,2)) {
            auto& o=object(a[1]);
            need(object(a[0]).type==launcher && o.type==layout && o.vertical && o.children.size()==2,"unsupported root layout");
            need(object(o.children[0]).type==text_view && object(o.children[1]).type==button,"expected fixture label followed by button");
            root=std::get<Ref>(a[1]); label=o.children[0]; push=o.children[1];
        } else if (is(0x71,"Ljava/lang/Integer;","toString","(I)Ljava/lang/String;",1)) {
            return std::to_string(std::get<int32_t>(a[0]));
        } else {
            fail("unsupported API: "+m.owner+"->"+m.name+m.sig);
        }
        return {};
    }
    Value run(const Method& method, const std::vector<Value>& args, unsigned depth) {
        need(depth<8,"fixture call limit");
        const auto& b=dex.data; const size_t p=method.code;
        need(p!=0,"parse error: missing method code");
        const unsigned count=b.u16(p), incoming=b.u16(p+2), units=b.u32(p+12);
        need(count<=32 && incoming==args.size() && incoming<=count && units<=4096 && !b.u16(p+6),
             "parse error: unsupported DEX code frame");
        b.bounds(p+16,size_t(units)*2);
        std::vector<Value> r(count);
        std::copy(args.begin(),args.end(),r.end()-incoming);
        size_t pc=0;
        const auto next=[&] {
            need(pc<units,"parse error: instruction crosses code boundary");
            return b.u16(p+16+(pc++)*2);
        };
        Value result;
        bool pending=false;
        const auto nib=[](unsigned v) { return (v&8) ? int(v)-16 : int(v); };
        const auto lit8=[](unsigned v) { return (v&128) ? int(v)-256 : int(v); };
        int budget=4096;
        while (pc<units) {
            need(budget-->0,"fixture instruction budget exceeded");
            const auto origin=pc;
            const auto jump=[&](uint16_t raw) {
                const int64_t dest=int64_t(origin)+std::bit_cast<int16_t>(raw);
                need(dest>=0 && dest<units,"parse error: branch target");
                pc=size_t(dest);
            };
            const auto instr=next(); const auto op=uint8_t(instr), hi=uint8_t(instr>>8);
            const unsigned aa=hi&15u, bb=hi>>4u;
            const bool has_result=pending; pending=false;
            switch (op) {
            case 0x0a: case 0x0c:
                need(has_result && (op==0x0a ? std::holds_alternative<int32_t>(result) :
                     (std::holds_alternative<Ref>(result) || std::holds_alternative<std::string>(result))),"parse error: invalid move-result");
                r.at(hi)=std::move(result); break;
            case 0x0e: need(method.sig.ends_with("V"),"parse error: invalid return-void"); return {};
            case 0x0f: need(method.sig.ends_with("I"),"parse error: invalid return"); return std::get<int32_t>(r.at(hi));
            case 0x12: r.at(aa)=int32_t(nib(bb)); break;
            case 0x13: r.at(hi)=int32_t(std::bit_cast<int16_t>(next())); break;
            case 0x14: {
                const auto low=next(), high=next();
                r.at(hi)=std::bit_cast<int32_t>(uint32_t(low)|(uint32_t(high)<<16)); break;
            }
            case 0x15: r.at(hi)=std::bit_cast<int32_t>(uint32_t(next())<<16); break;
            case 0x1a: r.at(hi)=dex.strings.at(next()); break;
            case 0x22: {
                const auto& type=dex.types.at(next());
                need(type==layout || type==text_view || type==button,"unsupported object allocation"); r.at(hi)=allocate(type); break;
            }
            case 0x35: case 0x37: {
                const auto offset=next();
                int32_t a=std::get<int32_t>(r.at(aa)), b=std::get<int32_t>(r.at(bb));
                if (op==0x35 ? a>=b : a<=b) jump(offset);
                break;
            }
            case 0x3b: {
                const auto offset=next();
                if (std::get<int32_t>(r.at(hi))>=0) jump(offset);
                break;
            }
            case 0x52: case 0x54: case 0x59: case 0x5b: {
                const auto i=next(); const auto& f=dex.fields.at(i); auto& o=object(r.at(bb));
                const bool integer=op==0x52 || op==0x59;
                need(o.type==f.owner && (integer ? f.type=="I" : f.type.starts_with("L")),"parse error: field type");
                if (op==0x52 || op==0x54) {
                    auto it=o.fields.find(i);
                    r.at(aa)=it==o.fields.end() ? (integer ? Value(int32_t(0)) : Value{}) : it->second;
                } else {
                    need(integer ? std::holds_alternative<int32_t>(r.at(aa)) : std::holds_alternative<Ref>(r.at(aa)),"invalid field value");
                    o.fields[i]=r.at(aa);
                }
                break;
            }
            case 0x6e: case 0x6f: case 0x70: case 0x71: {
                const auto& target=dex.methods.at(next()); const auto regs=next();
                const unsigned list[]{regs&15u,(regs>>4)&15u,(regs>>8)&15u,(regs>>12)&15u,aa};
                need(bb<=5,"parse error: invoke argument count");
                std::vector<Value> params;
                for (unsigned i=0;i<bb;++i) params.push_back(r.at(list[i]));
                result=target.code ? run(target,params,depth+1) : bridge(op,target,params);
                pending=!std::holds_alternative<std::monostate>(result); break;
            }
            case 0xb0: {
                auto lhs=uint32_t(std::get<int32_t>(r.at(aa)));
                auto rhs=uint32_t(std::get<int32_t>(r.at(bb)));
                r.at(aa)=std::bit_cast<int32_t>(lhs+rhs); break;
            }
            case 0xd8: {
                const auto arg=next();
                const auto lhs=uint32_t(std::get<int32_t>(r.at(arg&255u)));
                r.at(hi)=std::bit_cast<int32_t>(lhs+uint32_t(lit8(arg>>8))); break;
            }
            default: fail("unsupported opcode: "+std::to_string(op)+" in "+method.name);
            }
        }
        fail("parse error: method ended without a return");
    }
};

Engine::Engine(const std::filesystem::path& apk) : impl_(std::make_unique<Impl>(load(apk))) {}
Engine::~Engine()=default;
View Engine::view() const {
    if (impl_->scoreboard) fail("use scoreboard view for this resource");
    auto& label=impl_->object(impl_->label);
    auto& button=impl_->object(impl_->push);
    auto& root=impl_->object(impl_->root);
    View view{label.text,button.text};
    if (root.styled || label.styled || button.styled) {
        need(root.style.background && label.style.foreground && button.style.background && button.style.foreground &&
             label.style.height && button.style.height && label.style.text_size && button.style.text_size,
             "incomplete fixture style");
        view.style=ScreenStyle{root.style,label.style,button.style};
    }
    return view;
}
void Engine::click() { impl_->clicked(); }
const std::optional<Board>& Engine::board() const { return impl_->scoreboard; }
void Engine::click(size_t panel,size_t action) {
    need(impl_->scoreboard.has_value(),"scoreboard resource missing");
    auto& p=impl_->scoreboard->panels.at(panel);
    const auto delta=p.actions.at(action).delta;
    const auto& b=*impl_->scoreboard;
    if (impl_->match_score)
        p.score=std::get<int32_t>(impl_->run(*impl_->match_score,{p.score,delta,int32_t(b.history.size()+1),int32_t(b.rounds)},0));
    else p.score=std::get<int32_t>(impl_->run(*impl_->score_callback,{p.score,delta},0));
}
void Engine::finish_round() {
    need(impl_->match_winner!=nullptr,"match rule missing");
    auto& b=*impl_->scoreboard;
    if (b.history.size()>=size_t(b.rounds)) return;
    auto a=b.panels[0].score, c=b.panels[1].score;
    auto winner=std::get<int32_t>(impl_->run(*impl_->match_winner,{a,c},0));
    need(winner>=0 && winner<=2,"invalid DEX match winner");
    b.history.push_back({a,c,winner});
    if (b.history.size()<size_t(b.rounds)) for (auto& panel:b.panels) panel.score=0;
}
void Engine::restart_match() {
    need(impl_->match_winner!=nullptr,"match rule missing");
    auto& b=*impl_->scoreboard;
    b.history.clear();
    for (auto& panel:b.panels) panel.score=0;
}

}
