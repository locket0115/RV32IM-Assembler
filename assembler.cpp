#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace std;
using Num = int64_t;
using Word = uint32_t;
using Symbols = map<string, Num>;
using Args = vector<string>;
using Bytes = vector<uint8_t>;
constexpr Num TEXT_START = 0x10000, STACK_TOP = 0x40000;
constexpr Num MAX_SECTION = 0x4000000;
struct Error : runtime_error { using runtime_error::runtime_error; };
struct Unknown : Error { using Error::Error; };
[[noreturn]] void fail(const string& s) { throw Error(s); }
Num check(Num n, Num lo, Num hi, const string& what) {
    if (n < lo || n > hi) fail(what + " out of range: " + to_string(n));
    return n;
}
void count(const Args& a, size_t n) {
    if (a.size() != n) fail("expected " + to_string(n) + " operands, got " + to_string(a.size()));
}
string trim(const string& s) {
    auto a=s.find_first_not_of(" \t\r\n"), b=s.find_last_not_of(" \t\r\n");
    return a==string::npos ? "" : s.substr(a,b-a+1);
}
string hexn(Num n, int width=8) {
    ostringstream s; s << uppercase << hex << setw(width) << setfill('0') << static_cast<Word>(n); return s.str();
}
Num align_up(Num n, Num b) { return (n+b-1)&-b; }
Num signed32(Num n) {
    check(n,-2147483648LL,4294967295LL,"32-bit value");
    return n>2147483647LL ? n-4294967296LL : n;
}
const regex NAME(R"([A-Za-z_.][A-Za-z0-9_.]*)");
const regex LABEL(R"(^([A-Za-z_.][A-Za-z0-9_.]*)\s*:)" );
const Symbols PREDEFINED={{"TEXT_START",TEXT_START},{"_stack_top",STACK_TOP},{"_data_start",TEXT_START},{"_bss_start",TEXT_START},{"_bss_end",TEXT_START}};
const map<string,int> REG=[] {
    map<string,int> r; for(int i=0;i<32;++i) r["x"+to_string(i)]=i;
    istringstream s("zero ra sp gp tp t0 t1 t2 s0 s1 a0 a1 a2 a3 a4 a5 a6 a7 s2 s3 s4 s5 s6 s7 s8 s9 s10 s11 t3 t4 t5 t6");
    string n; for(int i=0;s>>n;++i) r[n]=i; r["fp"]=8; return r;
}();
const map<string,int> CSR={{"mstatus",0x300},{"mie",0x304},{"mtvec",0x305},{"mscratch",0x340},{"mepc",0x341},{"mcause",0x342},{"mtval",0x343},{"mip",0x344},{"mhartid",0xf14}};
const map<string,pair<int,int>> R={{"add",{0,0}},{"sub",{0,32}},{"sll",{1,0}},{"slt",{2,0}},{"sltu",{3,0}},{"xor",{4,0}},{"srl",{5,0}},{"sra",{5,32}},{"or",{6,0}},{"and",{7,0}},{"mul",{0,1}},{"mulh",{1,1}},{"mulhsu",{2,1}},{"mulhu",{3,1}},{"div",{4,1}},{"divu",{5,1}},{"rem",{6,1}},{"remu",{7,1}}};
const map<string,int> I={{"addi",0},{"slti",2},{"sltiu",3},{"xori",4},{"ori",6},{"andi",7}};
const map<string,pair<int,int>> SHIFT={{"slli",{1,0}},{"srli",{5,0}},{"srai",{5,32}}};
const map<string,int> LOAD={{"lb",0},{"lh",1},{"lw",2},{"lbu",4},{"lhu",5}}, STORE={{"sb",0},{"sh",1},{"sw",2}}, BRANCH={{"beq",0},{"bne",1},{"blt",4},{"bge",5},{"bltu",6},{"bgeu",7}}, CSR_OP={{"csrrw",1},{"csrrs",2},{"csrrc",3},{"csrrwi",5},{"csrrsi",6},{"csrrci",7}};
const map<string,Word> FIXED={{"ecall",0x73},{"ebreak",0x100073},{"fence",0x0ff0000f},{"mret",0x30200073},{"wfi",0x10500073}};
const set<string> PSEUDO={"li","la","mv","nop","not","neg","j","jr","call","ret","beqz","bnez","bgt","ble","bgtu","bleu","csrr","csrw","csrsi","csrci","csrs","bgtz","bltz"};
bool real(const string& s) { return R.count(s)||I.count(s)||SHIFT.count(s)||LOAD.count(s)||STORE.count(s)||BRANCH.count(s)||CSR_OP.count(s)||FIXED.count(s)||s=="lui"||s=="auipc"||s=="jal"||s=="jalr"; }
int reg(const string& s) { auto i=REG.find(s); if(i==REG.end()) fail("invalid register: "+s); return i->second; }

// Decode single-byte string and character literals without interpreting source as code.
string unquote(const string& s, char q) {
    if(s.size()<2||s.front()!=q||s.back()!=q) fail("expected quoted literal: "+s);
    string out;
    for(size_t i=1;i+1<s.size();++i) {
        char c=s[i]; if(c==q) fail("unexpected quote in literal");
        if(c!='\\') { out+=c; continue; }
        if(++i>=s.size()-1) fail("incomplete escape");
        c=s[i];
        switch(c) {
            case 'n': out+='\n'; break; case 't': out+='\t'; break;
            case 'r': out+='\r'; break; case 'b': out+='\b'; break;
            case 'a': out+='\a'; break; case 'f': out+='\f'; break;
            case 'v': out+='\v'; break; case '\\': case '\'': case '"': out+=c; break;
            case 'x': { if(i+2>=s.size()-1||!isxdigit((unsigned char)s[i+1])||!isxdigit((unsigned char)s[i+2])) fail("invalid hex escape"); out+=char(stoul(s.substr(i+1,2),nullptr,16)); i+=2; break; }
            default: if(c>='0'&&c<='7') { int n=c-'0'; for(int j=0;j<2&&i+1<s.size()-1&&s[i+1]>='0'&&s[i+1]<='7';++j) n=n*8+s[++i]-'0'; out+=char(check(n,0,255,"octal escape")); } else fail("unsupported escape");
        }
    } return out;
}
// Recursive-descent integer expressions, with C-style operator precedence.
class Expr {
    const string& s; const Symbols& syms; size_t p=0;
    void ws(){while(p<s.size()&&isspace((unsigned char)s[p])) ++p;}
    bool eat(const string& t){ws(); if(s.compare(p,t.size(),t)==0){p+=t.size();return true;}return false;}
    Num add(Num a,Num b){if((b>0&&a>INT64_MAX-b)||(b<0&&a<INT64_MIN-b)) fail("expression overflow");return a+b;}
    Num neg(Num a){if(a==INT64_MIN) fail("expression overflow");return -a;}
    Num mul(Num a,Num b){if(a&&b){if(a>0?(b>0?a>INT64_MAX/b:b<INT64_MIN/a):(b>0?a<INT64_MIN/b:b<INT64_MAX/a))fail("expression overflow");}return a*b;}
    Num primary(){ws(); if(eat("(")){Num n=bit_or();if(!eat(")"))fail("missing )");return n;} ws();if(p>=s.size())fail("missing expression operand");size_t st=p;char c=s[p];
        if(c=='\''){++p;bool end=false;while(p<s.size()){if(s[p]=='\\'){p+=2;continue;}if(s[p++]=='\''){end=true;break;}}if(!end)fail("unclosed character literal");auto v=unquote(s.substr(st,p-st),'\'');if(v.size()!=1)fail("character constant must be one byte");return (unsigned char)v[0];}
        if(isdigit((unsigned char)c)){int base=10;if(s.compare(p,2,"0x")==0||s.compare(p,2,"0X")==0){base=16;p+=2;}else if(s.compare(p,2,"0b")==0||s.compare(p,2,"0B")==0){base=2;p+=2;}size_t start=p;Num n=0;while(p<s.size()){char d=s[p];int k=isdigit((unsigned char)d)?d-'0':(d>='a'&&d<='f'?d-'a'+10:(d>='A'&&d<='F'?d-'A'+10:99));if(k>=base)break;n=add(mul(n,base),k);++p;}if(start==p)fail("invalid number");return n;}
        if(isalpha((unsigned char)c)||c=='_'||c=='.'){++p;while(p<s.size()&&(isalnum((unsigned char)s[p])||s[p]=='_'||s[p]=='.'))++p;string name=s.substr(st,p-st);auto it=syms.find(name);if(it==syms.end())throw Unknown("undefined symbol: "+name);refs.insert(name);return it->second;}
        fail("invalid expression: "+s);
    }
    Num unary(){if(eat("+"))return unary();if(eat("-"))return neg(unary());if(eat("~"))return ~unary();return primary();}
    Num product(){Num n=unary();for(;;){if(eat("*"))n=mul(n,unary());else if(eat("/")){Num b=unary();if(!b||(n==INT64_MIN&&b==-1))fail("invalid division");n/=b;}else if(eat("%")){Num b=unary();if(!b||(n==INT64_MIN&&b==-1))fail("invalid modulo");n%=b;}else return n;}}
    Num sum(){Num n=product();for(;;){if(eat("+"))n=add(n,product());else if(eat("-"))n=add(n,neg(product()));else return n;}}
    Num shift(){Num n=sum();for(;;){if(eat("<<")){Num b=check(sum(),0,63,"shift count");for(Num i=0;i<b;++i)n=mul(n,2);}else if(eat(">>")){Num b=check(sum(),0,63,"shift count");for(Num i=0;i<b;++i)n=n/2-(n<0&&n%2!=0);}else return n;}}
    Num bit_and(){Num n=shift();while(eat("&"))n&=shift();return n;}
    Num bit_xor(){Num n=bit_and();while(eat("^"))n^=bit_and();return n;}
    Num bit_or(){Num n=bit_xor();while(eat("|"))n|=bit_xor();return n;}
public:
    set<string> refs;
    Expr(const string& str,const Symbols& env):s(str),syms(env){}
    Num run(){Num n=bit_or();ws();if(p!=s.size())fail("invalid expression: "+s);return n;}
};
Num val(const string& s,const Symbols& syms){return Expr(s,syms).run();}
string strip_comment(const string& s){char q=0;for(size_t i=0;i<s.size();++i){char c=s[i];if(q){if(c=='\\')++i;else if(c==q)q=0;}else if(c=='\''||c=='"')q=c;else if(c=='#')return s.substr(0,i);}return s;}
Args operands(const string& s){if(trim(s).empty())return {};Args a;char q=0;int depth=0;size_t start=0;for(size_t i=0;i<s.size();++i){char c=s[i];if(q){if(c=='\\')++i;else if(c==q)q=0;}else if(c=='\''||c=='"')q=c;else if(c=='(')++depth;else if(c==')'){if(--depth<0)fail("unbalanced parentheses");}else if(c==','&&!depth){a.push_back(trim(s.substr(start,i-start)));start=i+1;}}if(q||depth)fail("unclosed quote or parentheses");a.push_back(trim(s.substr(start)));for(auto& x:a)if(x.empty())fail("empty operand");return a;}
struct Line { int number=0; string source,op; Args labels,args; int section=0; Num offset=0,size=0; };
vector<Line> parse(string source){if(source.compare(0,3,"\xef\xbb\xbf")==0)source.erase(0,3);istringstream input(source);string raw;vector<Line> lines;int n=0;while(getline(input,raw)){++n;try{Line l;l.number=n;l.source=raw;string s=trim(strip_comment(raw));smatch m;while(regex_search(s,m,LABEL)){l.labels.push_back(m[1]);s=trim(s.substr(m.length()));}if(s.empty()&&l.labels.empty())continue;auto pos=s.find_first_of(" \t\r");l.op=s.substr(0,pos);if(pos!=string::npos)l.args=operands(s.substr(pos));lines.push_back(l);}catch(const Error& e){fail("line "+to_string(n)+": "+e.what());}}return lines;}
int section_id(const string& s){if(s==".text")return 0;if(s==".data")return 1;if(s==".bss")return 2;return -1;}
int data_width(const string& s){return s==".byte"?1:s==".half"?2:s==".word"?4:0;}
bool meta(const string& s){return s.empty()||section_id(s)>=0||s==".equ"||s==".globl"||s==".global";}
Num directive_size(const string& op,const Args& a,Num pc,const Symbols& syms){if(int w=data_width(op)){if(a.empty())fail("missing data operands");return w*a.size();}if(op==".ascii"||op==".asciz"){if(a.empty())fail("missing string operands");Num n=0;for(auto& x:a)n+=unquote(x,'"').size()+(op==".asciz");return n;}if(op==".space"){count(a,1);return check(val(a[0],syms),0,MAX_SECTION,"space size");}if(op==".align"){count(a,1);return align_up(pc,Num(1)<<check(val(a[0],syms),0,26,"alignment exponent"))-pc;}fail("unsupported directive: "+op);}
struct Layout { Symbols syms; map<string,char> kinds; set<string> globals; array<Num,3> bases{},sizes{}; };
// Pass 1: determine symbol addresses and section sizes; repeat only address allocation
// if forward-referenced li or alignment changes an instruction's reserved size.
Layout layout(vector<Line>& lines){Layout out;Symbols constants={{"TEXT_START",TEXT_START},{"_stack_top",STACK_TOP}};set<string> seen;for(auto& [n,v]:PREDEFINED){seen.insert(n);out.kinds[n]='=';}
    for(auto& l:lines){try{for(auto& n:l.labels)if(!seen.insert(n).second)fail("duplicate symbol: "+n);if(l.op==".equ"){count(l.args,2);auto n=l.args[0];if(!regex_match(n,NAME))fail("invalid symbol: "+n);if(!seen.insert(n).second)fail("duplicate symbol: "+n);constants[n]=val(l.args[1],constants);out.kinds[n]='=';}if(l.op==".globl"||l.op==".global"){if(l.args.empty())fail("missing global symbol");for(auto& n:l.args){if(!regex_match(n,NAME))fail("invalid symbol: "+n);out.globals.insert(n);}}}catch(const Error& e){fail("line "+to_string(l.number)+": "+e.what());}}
    array<Num,3> bases={TEXT_START,TEXT_START,TEXT_START};Symbols old=PREDEFINED;old.insert(constants.begin(),constants.end());vector<Num> previous;
    for(int pass=0;pass<64;++pass){array<Num,3> offsets{};Symbols syms=constants;int sec=0;vector<Num> sizes;
        for(auto& l:lines){try{auto& op=l.op;auto& a=l.args;int next=section_id(op);if(next>=0){count(a,0);sec=next;}l.section=sec;l.offset=offsets[sec];l.size=0;Num pc=bases[sec]+l.offset;for(auto& n:l.labels){syms[n]=pc;out.kinds[n]="TDB"[sec];}Symbols env=old;for(auto& [n,v]:syms)env[n]=v;
            if(!meta(op)){if(sec==2&&op!=".space"&&op!=".align")fail("only .space/.align allowed in .bss");if(op[0]=='.')l.size=directive_size(op,a,pc,env);else if(real(op)||PSEUDO.count(op)){if(sec!=0)fail("instructions must be in .text");l.size=4;if(op=="la"){count(a,2);l.size=8;}else if(op=="li"){count(a,2);try{Num n=val(a[1],env);signed32(n);l.size=n>=-2048&&n<=2047?4:8;}catch(const Unknown&){l.size=8;}}}else fail("unsupported instruction: "+op);offsets[sec]+=l.size;if(offsets[sec]>MAX_SECTION)fail("section too large");}sizes.push_back(l.size);
        }catch(const Error& e){fail("line "+to_string(l.number)+": "+e.what());}}
        array<Num,3> nb={TEXT_START,align_up(TEXT_START+offsets[0],16),0};nb[2]=align_up(nb[1]+offsets[1],16);syms["_data_start"]=nb[1];syms["_bss_start"]=nb[2];syms["_bss_end"]=nb[2]+offsets[2];
        if(pass&&nb==bases&&syms==old&&sizes==previous){for(auto& n:out.globals)if(!syms.count(n))fail("undefined global symbol: "+n);out.syms=syms;out.bases=nb;out.sizes=offsets;return out;}bases=nb;old=syms;previous=sizes;
    }fail("layout did not converge (address-dependent sizes)");
}
using Inst=pair<string,Args>;
vector<Inst> expand(const string& op,const Args& a,Num pc,const Symbols& syms){
    if(op=="li"||op=="la"){count(a,2);reg(a[0]);Num raw=val(a[1],syms);if(op=="la")raw=static_cast<Word>(static_cast<Word>(raw)-static_cast<Word>(pc));Num v=signed32(raw);if(op=="li"&&raw>=-2048&&raw<=2047)return {{"addi",{a[0],"x0",to_string(v)}}};Num hi=(v+2048>=0?(v+2048)/4096:(v+2048-4095)/4096),lo=v-hi*4096;return {{op=="li"?"lui":"auipc",{a[0],to_string(hi&0xfffff)}},{"addi",{a[0],a[0],to_string(lo)}}};}
    if(op=="mv"||op=="not"||op=="neg"){count(a,2);if(op=="neg")return {{"sub",{a[0],"x0",a[1]}}};return {{op=="mv"?"addi":"xori",{a[0],a[1],op=="mv"?"0":"-1"}}};}
    if(op=="nop"){count(a,0);return {{"addi",{"x0","x0","0"}}};}
    if(op=="j"||op=="call"||(op=="jal"&&a.size()==1)){count(a,1);return {{"jal",{op=="j"?"x0":"ra",a[0]}}};}
    if(op=="ret"){count(a,0);return {{"jalr",{"x0","0(ra)"}}};}
    if(op=="jr"){count(a,1);return {{"jalr",{"x0","0("+a[0]+")"}}};}
    static const map<string,string> zero={{"beqz","beq"},{"bnez","bne"},{"bltz","blt"},{"bgtz","blt"}};
    if(zero.count(op)){count(a,2);return {{zero.at(op),op=="bgtz"?Args{"x0",a[0],a[1]}:Args{a[0],"x0",a[1]}}};}
    static const map<string,string> rev={{"bgt","blt"},{"ble","bge"},{"bgtu","bltu"},{"bleu","bgeu"}};
    if(rev.count(op)){count(a,3);return {{rev.at(op),{a[1],a[0],a[2]}}};}
    if(op=="csrr"){count(a,2);return {{"csrrs",{a[0],a[1],"x0"}}};}
    static const map<string,string> csr={{"csrw","csrrw"},{"csrs","csrrs"},{"csrsi","csrrsi"},{"csrci","csrrci"}};
    if(csr.count(op)){count(a,2);return {{csr.at(op),{"x0",a[0],a[1]}}};}
    return {{op,a}};
}
Word iword(Word op,Word rd,Word f,Word rs1,Num imm){return ((Word(imm)&0xfff)<<20)|(rs1<<15)|(f<<12)|(rd<<7)|op;}
pair<Num,int> mem(const string& s,const Symbols& syms){static const regex p(R"((.*)\(\s*([^()]+?)\s*\))");smatch m;if(!regex_match(s,m,p))fail("expected offset(register): "+s);string off=trim(m[1]);return {check(val(off.empty()?"0":off,syms),-2048,2047,"memory offset"),reg(trim(m[2]))};}
Num relative(const string& s,const Layout& l,Num pc,Num lo,Num hi){Expr e(s,l.syms);Num v=e.run();for(auto& n:e.refs){if(l.kinds.at(n)!='='||PREDEFINED.count(n)){if(v<INT64_MIN+pc)fail("relative address overflow");v-=pc;break;}}check(v,lo,hi,"PC-relative offset");if(v%2)fail("odd PC-relative offset");return v;}
// Encode real 32-bit instructions; use unsigned bit operations for field placement.
Word encode(const string& op,const Args& a,Num pc,const Layout& l){auto& syms=l.syms;
    if(R.count(op)){count(a,3);auto [f,g]=R.at(op);return (Word(g)<<25)|(Word(reg(a[2]))<<20)|(Word(reg(a[1]))<<15)|(Word(f)<<12)|(Word(reg(a[0]))<<7)|0x33;}
    if(I.count(op)||SHIFT.count(op)){count(a,3);Num v=val(a[2],syms);int f;if(SHIFT.count(op)){auto [ff,g]=SHIFT.at(op);f=ff;v=check(v,0,31,"shift immediate")|(g<<5);}else{f=I.at(op);v=check(v,-2048,2047,"I immediate");}return iword(0x13,reg(a[0]),f,reg(a[1]),v);}
    if(LOAD.count(op)||op=="jalr"){count(a,2);auto [v,r]=mem(a[1],syms);return iword(op=="jalr"?0x67:3,reg(a[0]),op=="jalr"?0:LOAD.at(op),r,v);}
    if(STORE.count(op)){count(a,2);auto [imm,r]=mem(a[1],syms);Word v=Word(imm)&0xfff;return ((v>>5)<<25)|(Word(reg(a[0]))<<20)|(Word(r)<<15)|(Word(STORE.at(op))<<12)|((v&31)<<7)|0x23;}
    if(BRANCH.count(op)){count(a,3);Word v=Word(relative(a[2],l,pc,-4096,4094))&0x1fff;return ((v>>12)<<31)|(((v>>5)&63)<<25)|(Word(reg(a[1]))<<20)|(Word(reg(a[0]))<<15)|(Word(BRANCH.at(op))<<12)|(((v>>1)&15)<<8)|(((v>>11)&1)<<7)|0x63;}
    if(op=="lui"||op=="auipc"){count(a,2);Word v=Word(check(val(a[1],syms),-524288,1048575,"U immediate"));return ((v&0xfffff)<<12)|(Word(reg(a[0]))<<7)|(op=="lui"?0x37:0x17);}
    if(op=="jal"){count(a,2);Word v=Word(relative(a[1],l,pc,-1048576,1048574))&0x1fffff;return ((v>>20)<<31)|(((v>>1)&0x3ff)<<21)|(((v>>11)&1)<<20)|(((v>>12)&0xff)<<12)|(Word(reg(a[0]))<<7)|0x6f;}
    if(CSR_OP.count(op)){count(a,3);int f=CSR_OP.at(op);Num csr=CSR.count(a[1])?CSR.at(a[1]):val(a[1],syms);return iword(0x73,reg(a[0]),f,f>=5?check(val(a[2],syms),0,31,"CSR immediate"):reg(a[2]),check(csr,0,4095,"CSR number"));}
    if(FIXED.count(op)){count(a,0);return FIXED.at(op);}fail("unsupported instruction: "+op);
}
void emit(Bytes& b,Num v,int w){Word x=Word(v);for(int i=0;i<w;++i)b.push_back(uint8_t(x>>(8*i)));}
string join(const Args& a){string s;for(auto& x:a){if(!s.empty())s+=", ";s+=x;}return s;}
struct Result { Bytes image; string listing; vector<string> warnings; };
// Pass 2: emit bytes into independent text and data buffers, not bss.
Result assemble(const string& source){auto lines=parse(source);auto l=layout(lines);array<Bytes,2> buffers;vector<pair<Num,string>> listing;Result result;
    for(auto& line:lines){auto& op=line.op;auto& a=line.args;int sec=line.section;Num pc=l.bases[sec]+line.offset;if(meta(op)||sec==2)continue;
        try{auto& buf=buffers[sec];if(Num(buf.size())!=line.offset)fail("internal location counter mismatch");Bytes data;
            if(op[0]=='.'){int w=data_width(op);if(w){if(pc%w)result.warnings.push_back("line "+to_string(line.number)+": unaligned "+op+" at 0x"+hexn(pc));for(auto& x:a)emit(data,check(val(x,l.syms),-(Num(1)<<(8*w-1)),(Num(1)<<(8*w))-1,op+" value"),w);}else if(op==".ascii"||op==".asciz"){for(auto& x:a){string s=unquote(x,'"');data.insert(data.end(),s.begin(),s.end());if(op==".asciz")data.push_back(0);}}else data.resize(line.size,0);
                for(size_t off=0;off<data.size();off+=4){string h;for(size_t i=off;i<min(off+4,data.size());++i){if(!h.empty())h+=' ';h+=hexn(data[i],2);}h.resize(11,' ');listing.emplace_back(pc+off,h+"  "+(off?"":trim(line.source)));}
            }else{if(pc%4)fail("instruction address must be 4-byte aligned");auto ins=expand(op,a,pc,l.syms);for(size_t i=0;i<ins.size();++i){auto& [mn,ar]=ins[i];Num addr=pc+4*i;Word word=encode(mn,ar,addr,l);emit(data,word,4);listing.emplace_back(addr,hexn(word)+"     "+(i?"":trim(line.source))+"    ["+mn+(ar.empty()?"":" "+join(ar))+"]");}}
            if(Num(data.size())!=line.size)fail("internal pass size mismatch");
            buf.insert(buf.end(),data.begin(),data.end());
        }catch(const Error& e){fail("line "+to_string(line.number)+": "+e.what());}}
    Num pad=l.bases[1]-TEXT_START-Num(buffers[0].size());result.image=move(buffers[0]);result.image.resize(result.image.size()+pad,0);result.image.insert(result.image.end(),buffers[1].begin(),buffers[1].end());sort(listing.begin(),listing.end());ostringstream report;report<<"ADDRESS    MACHINE CODE / DATA     SOURCE [expanded]\n";for(auto& [addr,s]:listing)report<<hexn(addr)<<"   "<<s<<'\n';if(pad)report<<hexn(TEXT_START+l.sizes[0])<<"   "<<pad<<" bytes zero padding before .data\n";report<<"\nSYMBOLS\n";for(auto& [n,v]:l.syms)report<<left<<setw(24)<<n<<" "<<hexn(v)<<" "<<l.kinds.at(n)<<" "<<(l.globals.count(n)?"G":"")<<'\n';result.listing=report.str();return result;
}
int main(int argc,char** argv){namespace fs=filesystem;try{fs::path src,out;bool no_listing=false;for(int i=1;i<argc;++i){string arg=argv[i];if(arg=="--help"||arg=="-h"){cout<<"Usage: assembler <source.s> [-o output.bin] [--no-listing]\n";return 0;}if(arg=="-o"||arg=="--output"){if(++i>=argc)fail("missing output path");out=argv[i];}else if(arg=="--no-listing")no_listing=true;else if(!arg.empty()&&arg[0]=='-')fail("unknown option: "+arg);else if(src.empty())src=arg;else fail("only one source file supported");}if(src.empty())fail("Usage: assembler <source.s> [-o output.bin] [--no-listing]");if(out.empty()){out=src;out.replace_extension(".bin");}auto lst=out;lst.replace_extension(".lst");if(fs::weakly_canonical(src)==fs::weakly_canonical(out)||(!no_listing&&fs::weakly_canonical(src)==fs::weakly_canonical(lst))||(!no_listing&&fs::weakly_canonical(out)==fs::weakly_canonical(lst)))fail("input/output/listing paths must be distinct");ifstream in(src,ios::binary);if(!in)fail("cannot open source: "+src.string());ostringstream source;source<<in.rdbuf();if(in.bad())fail("cannot read source");auto r=assemble(source.str());if(!out.parent_path().empty())fs::create_directories(out.parent_path());if(!no_listing){ofstream f(lst,ios::binary);if(!f||!(f<<r.listing)||!(f.flush()))fail("cannot write listing");}ofstream f(out,ios::binary);if(!f||(!r.image.empty()&&!f.write(reinterpret_cast<const char*>(r.image.data()),r.image.size()))||!(f.flush()))fail("cannot write binary");for(auto& w:r.warnings)cerr<<"warning: "<<w<<'\n';cout<<out.string()<<": "<<r.image.size()<<" bytes, load/PC = 0x"<<hexn(TEXT_START)<<'\n';return 0;}catch(const exception& e){cerr<<"error: "<<e.what()<<'\n';return 1;}}
