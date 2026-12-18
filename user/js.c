/* NOCTIS bare-metal JavaScript subset runtime. Freestanding C, 32-bit ints, no libc. */
#include "js.h"
typedef unsigned int usize;
static int slen(const char *s){int n=0;while(s[n])n++;return n;}
static int seqn(const char *a,int an,const char *b,int bn){if(an!=bn)return 0;for(int i=0;i<an;i++)if(a[i]!=b[i])return 0;return 1;}
static int seq(const char *a,const char *b){return seqn(a,slen(a),b,slen(b));}
enum{TK_EOF,TK_NUM,TK_STR,TK_ID,TK_PUNCT};
typedef struct{int kind;int num;char *text;int len;}Token;
enum{NT_NUM=1,NT_STR,NT_BOOL,NT_NULL,NT_VAR,NT_BIN,NT_UN,NT_ASSIGN,NT_CALL,NT_LIST,NT_EXPR,NT_LET,NT_IF,NT_WHILE,NT_RETURN,NT_BLOCK,NT_NOP};
enum{OP_ADD=1,OP_SUB,OP_MUL,OP_DIV,OP_MOD,OP_EQ,OP_NE,OP_LT,OP_LE,OP_GT,OP_GE,OP_AND,OP_OR};
enum{V_NUM=1,V_STR,V_BOOL,V_NULL,V_UNDEF};
typedef struct{int type;int a,b,c,next;char *name;int nlen;int val;}Node;
typedef struct{char *name;int nlen;int used;int np;char *pname[4];int plen[4];int body;}Func;
typedef struct{int t;int i;char *s;}Val;
typedef struct{char *name;int nlen;int t;int i;char *s;}Var;
#define MAX_NODES 1400
#define MAX_FUNCS 40
#define MAX_FRAMES 24
#define MAX_LOCALS 40
#define MAX_STRHEAP 48000
#define MAX_CODE 20000
#define STEP_LIMIT 2000000
typedef struct{char code[MAX_CODE];int codeused;char heap[MAX_STRHEAP];int heaptop;Node nodes[MAX_NODES];int nn;Func funcs[MAX_FUNCS];int nf;Var vars[MAX_FRAMES][MAX_LOCALS];int nv[MAX_FRAMES];int depth;char *p;Token tk;int had_error;int ret_flag;Val ret_val;long steps;}State;
static State S;
static void write_int(int v){char b[16];int i=0;unsigned int u;if(v<0){js_write("-");u=(unsigned int)(-v);}else u=(unsigned int)v;if(u==0)b[i++]='0';while(u){b[i++]=(char)('0'+(u%10));u/=10;}char out[17];int j=0;while(i>0)out[j++]=b[--i];out[j]=0;js_write(out);}
static void err(const char *msg){if(!S.had_error){S.had_error=1;js_write("\n! ");js_write(msg);js_write("\n");}}
static void syntax(const char *msg){err("SyntaxError: unexpected token or input");(void)msg;}
static int new_node(int type){if(S.nn>=MAX_NODES){err("Error: AST pool exhausted");return 0;}int i=S.nn++;Node *n=&S.nodes[i];n->type=type;n->a=n->b=n->c=-1;n->next=-1;n->name=0;n->nlen=0;n->val=0;return i;}
static Val vnum(int i){Val v;v.t=V_NUM;v.i=i;v.s=0;return v;}
static Val vbool(int i){Val v;v.t=V_BOOL;v.i=i?1:0;v.s=0;return v;}
static Val vnull(void){Val v;v.t=V_NULL;v.i=0;v.s=0;return v;}
static Val vundef(void){Val v;v.t=V_UNDEF;v.i=0;v.s=0;return v;}
static Val vstr(char *s){Val v;v.t=V_STR;v.i=0;v.s=s;return v;}
static int truthy(Val v){if(v.t==V_NUM)return v.i!=0;if(v.t==V_STR)return v.s&&v.s[0];if(v.t==V_BOOL)return v.i!=0;return 0;}
static void print_val(Val v){if(v.t==V_NUM)write_int(v.i);else if(v.t==V_STR)js_write(v.s?v.s:"");else if(v.t==V_BOOL)js_write(v.i?"true":"false");else if(v.t==V_NULL)js_write("null");else js_write("undefined");}
static char *alloc_str(int n){if(n+1>MAX_STRHEAP-S.heaptop){err("Error: string heap exhausted");return "";}char *d=&S.heap[S.heaptop];S.heaptop+=n+1;d[n]=0;return d;}
static char *val_to_str(Val v){if(v.t==V_STR)return v.s?v.s:"";if(v.t==V_NUM){char tmp[16];int i=0;int x=v.i;if(x<0){tmp[i++]='-';x=-x;}char rev[12];int j=0;if(x==0)rev[j++]='0';while(x){rev[j++]=(char)('0'+x%10);x/=10;}while(j>0)tmp[i++]=rev[--j];char *d=alloc_str(i);for(int k=0;k<i;k++)d[k]=tmp[k];return d;}if(v.t==V_BOOL)return v.i?"true":"false";if(v.t==V_NULL)return "null";return "undefined";}
static void advance(void){char *p=S.p;for(;;){while(*p==' '||*p=='\t'||*p=='\r'||*p=='\n')p++;if(p[0]=='/'&&p[1]=='/'){while(*p&&*p!='\n')p++;continue;}if(p[0]=='/'&&p[1]=='*'){p+=2;while(*p&&!(p[0]=='*'&&p[1]=='/'))p++;if(*p)p+=2;continue;}break;}S.tk.text=p;S.tk.len=0;S.tk.num=0;if(!*p){S.tk.kind=TK_EOF;S.p=p;return;}char c=*p;
if(c>='0'&&c<='9'){int v=0;while(*p>='0'&&*p<='9'){v=v*10+(*p-'0');p++;}S.tk.kind=TK_NUM;S.tk.num=v;S.tk.len=(int)(p-S.tk.text);S.p=p;return;}
if(c=='"'||c=='\''){char quote=*p++;char *start=p;char *w=p;while(*p&&*p!=quote){if(*p=='\\'){p++;char e=*p;char out=e=='n'?'\n':e=='t'?'\t':e=='r'?'\r':e;if(e==0)break;*w++=out;p++;}else *w++=*p++;}if(*p==quote)p++;*w=0;S.tk.kind=TK_STR;S.tk.text=start;S.tk.len=(int)(w-start);S.p=p;return;}
if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'){while((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||*p=='_')p++;S.tk.kind=TK_ID;S.tk.len=(int)(p-S.tk.text);S.p=p;return;}
int l=1;if((c=='='&&p[1]=='='&&p[2]=='=')||(c=='!'&&p[1]=='='&&p[2]=='='))l=3;else if((c=='='&&p[1]=='=')||(c=='!'&&p[1]=='=')||(c=='<'&&p[1]=='=')||(c=='>'&&p[1]=='=')||(c=='&'&&p[1]=='&')||(c=='|'&&p[1]=='|'))l=2;S.tk.kind=TK_PUNCT;S.tk.text=p;S.tk.len=l;S.p=p+l;}
static int tt(const char *s){int n=slen(s);if(S.tk.len!=n)return 0;for(int i=0;i<n;i++)if(S.tk.text[i]!=s[i])return 0;return 1;}
static int punct(const char *s){return S.tk.kind==TK_PUNCT&&tt(s);}
static int word(const char *s){return S.tk.kind==TK_ID&&tt(s);}
static void next(void){advance();}
static void need(const char *s){if(punct(s))next();else{syntax(s);}}
static int parse_expr(void);static int parse_assign(void);static int parse_stmt(void);
static int parse_arglist(void){int head=-1,tail=-1;if(punct(")")){next();return -1;}for(;;){int e=parse_expr();int n=new_node(NT_LIST);S.nodes[n].a=e;if(tail<0)head=n;else S.nodes[tail].next=n;tail=n;if(punct(",")){next();continue;}need(")");break;}return head;}
static int parse_primary(void){if(S.tk.kind==TK_NUM){int n=new_node(NT_NUM);S.nodes[n].val=S.tk.num;next();return n;}if(S.tk.kind==TK_STR){int n=new_node(NT_STR);S.nodes[n].name=S.tk.text;S.nodes[n].nlen=S.tk.len;next();return n;}if(word("true")){int n=new_node(NT_BOOL);S.nodes[n].val=1;next();return n;}if(word("false")){int n=new_node(NT_BOOL);S.nodes[n].val=0;next();return n;}if(word("null")){int n=new_node(NT_NULL);next();return n;}if(S.tk.kind==TK_ID){char *name=S.tk.text;int nl=S.tk.len;next();while(punct(".")){next();if(S.tk.kind!=TK_ID){syntax("property name");break;}int nl2=S.tk.len;char *nb=alloc_str(nl+1+nl2);for(int i=0;i<nl;i++)nb[i]=name[i];nb[nl]='.';for(int i=0;i<nl2;i++)nb[nl+1+i]=S.tk.text[i];nb[nl+1+nl2]=0;name=nb;nl=nl+1+nl2;next();}if(punct("(")){next();int args=parse_arglist();int n=new_node(NT_CALL);S.nodes[n].name=name;S.nodes[n].nlen=nl;S.nodes[n].a=args;return n;}int n=new_node(NT_VAR);S.nodes[n].name=name;S.nodes[n].nlen=nl;return n;}if(punct("(")){next();int e=parse_expr();need(")");return e;}syntax("expression");next();return new_node(NT_NULL);}
static int parse_unary(void){if(punct("-")||punct("!")){char op=S.tk.text[0];next();int e=parse_unary();int n=new_node(NT_UN);S.nodes[n].c=op=='-'?1:2;S.nodes[n].a=e;return n;}return parse_primary();}
static int parse_mul(void){int l=parse_unary();while(punct("*")||punct("/")||punct("%")){char op=S.tk.text[0];next();int r=parse_unary();int n=new_node(NT_BIN);S.nodes[n].a=l;S.nodes[n].b=r;S.nodes[n].c=op=='*'?OP_MUL:op=='/'?OP_DIV:OP_MOD;l=n;}return l;}
static int parse_add(void){int l=parse_mul();while(punct("+")||punct("-")){char op=S.tk.text[0];next();int r=parse_mul();int n=new_node(NT_BIN);S.nodes[n].a=l;S.nodes[n].b=r;S.nodes[n].c=op=='+'?OP_ADD:OP_SUB;l=n;}return l;}
static int parse_rel(void){int l=parse_add();while(punct("<")||punct("<=")||punct(">")||punct(">=")){int op=punct("<")?OP_LT:punct("<=")?OP_LE:punct(">")?OP_GT:OP_GE;next();int r=parse_add();int n=new_node(NT_BIN);S.nodes[n].a=l;S.nodes[n].b=r;S.nodes[n].c=op;l=n;}return l;}
static int parse_eq(void){int l=parse_rel();while(punct("==")||punct("!=")||punct("===")||punct("!==")){int ne=S.tk.text[0]=='!';next();int r=parse_rel();int n=new_node(NT_BIN);S.nodes[n].a=l;S.nodes[n].b=r;S.nodes[n].c=ne?OP_NE:OP_EQ;l=n;}return l;}
static int parse_and(void){int l=parse_eq();while(punct("&&")){next();int r=parse_eq();int n=new_node(NT_BIN);S.nodes[n].a=l;S.nodes[n].b=r;S.nodes[n].c=OP_AND;l=n;}return l;}
static int parse_or(void){int l=parse_and();while(punct("||")){next();int r=parse_and();int n=new_node(NT_BIN);S.nodes[n].a=l;S.nodes[n].b=r;S.nodes[n].c=OP_OR;l=n;}return l;}
static int parse_assign(void){int l=parse_or();if(punct("=")){if(S.nodes[l].type!=NT_VAR){syntax("assignment");next();return l;}next();int r=parse_assign();int n=new_node(NT_ASSIGN);S.nodes[n].name=S.nodes[l].name;S.nodes[n].nlen=S.nodes[l].nlen;S.nodes[n].a=r;return n;}return l;}
static int parse_expr(void){return parse_assign();}
static int parse_block(void){need("{");int head=-1,tail=-1;while(!punct("}")&&S.tk.kind!=TK_EOF&&!S.had_error){int st=parse_stmt();if(st==-1)continue;if(tail<0)head=st;else S.nodes[tail].next=st;tail=st;}need("}");int n=new_node(NT_BLOCK);S.nodes[n].a=head;return n;}
static int parse_stmt(void){
if(punct(";")){next();return new_node(NT_NOP);}if(punct("{"))return parse_block();
if(word("let")||word("const")||word("var")){next();if(S.tk.kind!=TK_ID){syntax("var name");return new_node(NT_NOP);}char *name=S.tk.text;int nl=S.tk.len;next();int e=-1;if(punct("=")){next();e=parse_expr();}need(";");int n=new_node(NT_LET);S.nodes[n].name=name;S.nodes[n].nlen=nl;S.nodes[n].a=e;return n;}
if(word("if")){next();need("(");int c=parse_expr();need(")");int t=parse_stmt();int e=-1;if(word("else")){next();e=parse_stmt();}int n=new_node(NT_IF);S.nodes[n].a=c;S.nodes[n].b=t;S.nodes[n].c=e;return n;}
if(word("while")){next();need("(");int c=parse_expr();need(")");int b=parse_stmt();int n=new_node(NT_WHILE);S.nodes[n].a=c;S.nodes[n].b=b;return n;}
if(word("return")){next();int e=-1;if(!punct(";"))e=parse_expr();need(";");int n=new_node(NT_RETURN);S.nodes[n].a=e;return n;}
if(word("function")){next();if(S.tk.kind!=TK_ID){syntax("function name");return new_node(NT_NOP);}char *fn=S.tk.text;int fl=S.tk.len;next();if(S.nf>=MAX_FUNCS){err("Error: function pool exhausted");return new_node(NT_NOP);}int fi=S.nf++;Func *F=&S.funcs[fi];F->name=fn;F->nlen=fl;F->used=1;F->np=0;F->body=-1;need("(");if(!punct(")"))for(;;){if(S.tk.kind!=TK_ID){syntax("param");break;}if(F->np>=4){err("Error: max 4 parameters");break;}F->pname[F->np]=S.tk.text;F->plen[F->np]=S.tk.len;F->np++;next();if(punct(",")){next();continue;}break;}need(")");F->body=parse_block();return new_node(NT_NOP);}
int e=parse_expr();need(";");int n=new_node(NT_EXPR);S.nodes[n].a=e;return n;}
static Val getvar(char *name,int nl){for(int f=S.depth;f>=0;f--)for(int i=0;i<S.nv[f];i++)if(seqn(S.vars[f][i].name,S.vars[f][i].nlen,name,nl)){Val v;v.t=S.vars[f][i].t;v.i=S.vars[f][i].i;v.s=S.vars[f][i].s;return v;}err("ReferenceError: variable is not defined");return vundef();}
static void setvar(char *name,int nl,Val v){for(int f=S.depth;f>=0;f--)for(int i=0;i<S.nv[f];i++)if(seqn(S.vars[f][i].name,S.vars[f][i].nlen,name,nl)){S.vars[f][i].t=v.t;S.vars[f][i].i=v.i;S.vars[f][i].s=v.s;return;}if(S.depth==0){if(S.nv[0]>=MAX_LOCALS){err("Error: too many globals");return;}Var *x=&S.vars[0][S.nv[0]++];x->name=name;x->nlen=nl;x->t=v.t;x->i=v.i;x->s=v.s;return;}err("ReferenceError: assignment to undeclared variable");}
static void declare(char *name,int nl,Val v){for(int i=0;i<S.nv[S.depth];i++)if(seqn(S.vars[S.depth][i].name,S.vars[S.depth][i].nlen,name,nl)){S.vars[S.depth][i].t=v.t;S.vars[S.depth][i].i=v.i;S.vars[S.depth][i].s=v.s;return;}if(S.nv[S.depth]>=MAX_LOCALS){err("Error: too many variables");return;}Var *x=&S.vars[S.depth][S.nv[S.depth]++];x->name=name;x->nlen=nl;x->t=v.t;x->i=v.i;x->s=v.s;}
static int asnum(Val v,int *out){if(v.t==V_NUM){*out=v.i;return 1;}if(v.t==V_BOOL){*out=v.i?1:0;return 1;}err("TypeError: expected number");return 0;}
static Val eval_expr(int ni);static void eval_stmt(int ni);
static Val call_function(Func *F,int arglist){if(S.depth+1>=MAX_FRAMES){err("RangeError: call stack exhausted");return vundef();}int olddepth=S.depth;S.depth++;S.nv[S.depth]=0;Val args[4];int nargs=0;int a=arglist;while(a>=0){if(nargs<4)args[nargs]=eval_expr(S.nodes[a].a);nargs++;a=S.nodes[a].next;if(S.had_error)break;}if(S.had_error){S.nv[S.depth]=0;S.depth=olddepth;return vundef();}for(int i=0;i<F->np&&i<nargs;i++)declare(F->pname[i],F->plen[i],args[i]);S.ret_flag=0;S.ret_val=vundef();eval_stmt(F->body);Val r=S.ret_flag?S.ret_val:vundef();S.ret_flag=0;S.nv[S.depth]=0;S.depth=olddepth;return r;}
static Val eval_expr(int ni){if(S.had_error||ni<0)return vundef();Node *n=&S.nodes[ni];S.steps++;if(S.steps>STEP_LIMIT){err("Error: execution step limit exceeded");return vundef();}switch(n->type){
case NT_NUM:return vnum(n->val);case NT_STR:return vstr(n->name?n->name:"");case NT_BOOL:return vbool(n->val);case NT_NULL:return vnull();case NT_VAR:return getvar(n->name,n->nlen);
case NT_UN:{Val v=eval_expr(n->a);int x;if(n->c==1){if(!asnum(v,&x))return vundef();return vnum(-x);}return vbool(!truthy(v));}
case NT_ASSIGN:{Val v=eval_expr(n->a);if(!S.had_error)setvar(n->name,n->nlen,v);return v;}
case NT_BIN:{int op=n->c;if(op==OP_AND){Val l=eval_expr(n->a);if(!truthy(l)||S.had_error)return l;return eval_expr(n->b);}if(op==OP_OR){Val l=eval_expr(n->a);if(truthy(l)||S.had_error)return l;return eval_expr(n->b);}Val L=eval_expr(n->a),R=eval_expr(n->b);if(S.had_error)return vundef();if(op==OP_ADD){if(L.t==V_STR||R.t==V_STR){char *ls=val_to_str(L),*rs=val_to_str(R);if(S.had_error)return vundef();int a=slen(ls),b=slen(rs);char *d=alloc_str(a+b);for(int i=0;i<a;i++)d[i]=ls[i];for(int i=0;i<b;i++)d[a+i]=rs[i];d[a+b]=0;return vstr(d);}int x,y;if(!asnum(L,&x)||!asnum(R,&y))return vundef();return vnum(x+y);}if(L.t==V_STR&&R.t==V_STR&&(op==OP_EQ||op==OP_NE)){int e=seq(L.s,R.s);return vbool(op==OP_EQ?e:!e);}if((op==OP_EQ||op==OP_NE)&&(L.t==V_NULL||L.t==V_UNDEF)&&(R.t==V_NULL||R.t==V_UNDEF))return vbool(op==OP_EQ);if(op==OP_EQ||op==OP_NE){int x,y;if(!asnum(L,&x)||!asnum(R,&y))return vundef();return vbool(op==OP_EQ?x==y:x!=y);}if(L.t==V_STR&&R.t==V_STR){int c=0,i=0;while(L.s[i]&&R.s[i]&&L.s[i]==R.s[i])i++;c=(unsigned char)L.s[i]-(unsigned char)R.s[i];return vbool(op==OP_LT?c<0:op==OP_LE?c<=0:op==OP_GT?c>0:c>=0);}int x,y;if(!asnum(L,&x)||!asnum(R,&y))return vundef();switch(op){case OP_SUB:return vnum(x-y);case OP_MUL:return vnum(x*y);case OP_DIV:if(y==0){err("RangeError: division by zero");return vundef();}return vnum(x/y);case OP_MOD:if(y==0){err("RangeError: division by zero");return vundef();}return vnum(x%y);case OP_LT:return vbool(x<y);case OP_LE:return vbool(x<=y);case OP_GT:return vbool(x>y);case OP_GE:return vbool(x>=y);}return vundef();}
case NT_CALL:{for(int i=0;i<S.nf;i++)if(S.funcs[i].used&&seqn(S.funcs[i].name,S.funcs[i].nlen,n->name,n->nlen))return call_function(&S.funcs[i],n->a);if(seqn(n->name,n->nlen,"print",5)){int a=n->a;int first=1;while(a>=0){Val v=eval_expr(S.nodes[a].a);if(S.had_error)return vundef();if(!first)js_write(" ");print_val(v);first=0;a=S.nodes[a].next;}js_write("\n");return vundef();}
if(seqn(n->name,n->nlen,"os.getpid",9))return vnum(njs_getpid());
if(seqn(n->name,n->nlen,"os.getppid",10))return vnum(njs_getppid());
if(seqn(n->name,n->nlen,"os.yield",8)){njs_yield();return vnum(0);}
if(seqn(n->name,n->nlen,"os.exit",7)){Val v=n->a>=0?eval_expr(S.nodes[n->a].a):vnum(0);int c=(v.t==V_NUM)?v.i:0;njs_exit(c);return vundef();}
if(seqn(n->name,n->nlen,"os.spawn",8)){Val v=n->a>=0?eval_expr(S.nodes[n->a].a):vundef();if(S.had_error)return vundef();if(v.t==V_NUM){v.i=v.i;}else if(v.t!=V_STR){err("TypeError: os.spawn requires a string argument");return vundef();}return vnum(njs_spawn(v.t==V_STR?v.s:val_to_str(v)));}
if(seqn(n->name,n->nlen,"os.wait",7)){Val v=n->a>=0?eval_expr(S.nodes[n->a].a):vundef();int pid;if(S.had_error)return vundef();if(v.t!=V_NUM){err("TypeError: os.wait requires a pid number");return vundef();}pid=v.i;return vnum(njs_wait(pid));}
if(seqn(n->name,n->nlen,"os.args",7)){static char abuf[96];int l=njs_getargs(abuf,95);if(l<0)l=0;if(l>95)l=95;abuf[l]=0;return vstr(abuf);}
if(seqn(n->name,n->nlen,"os.peek",7)){Val v=n->a>=0?eval_expr(S.nodes[n->a].a):vundef();if(S.had_error)return vundef();if(v.t!=V_NUM){err("TypeError: os.peek requires an address number");return vundef();}return vnum(njs_peek(v.i));}
err("ReferenceError: unknown function");return vundef();}
default:return vundef();}}
static void eval_stmt(int ni){if(S.had_error||S.ret_flag||ni<0)return;Node *n=&S.nodes[ni];S.steps++;if(S.steps>STEP_LIMIT){err("Error: execution step limit exceeded");return;}switch(n->type){case NT_NOP:return;case NT_EXPR:eval_expr(n->a);return;case NT_LET:{Val v=n->a>=0?eval_expr(n->a):vundef();if(!S.had_error)declare(n->name,n->nlen,v);return;}case NT_IF:{Val c=eval_expr(n->a);if(S.had_error)return;if(truthy(c))eval_stmt(n->b);else if(n->c>=0)eval_stmt(n->c);return;}case NT_WHILE:while(!S.had_error&&!S.ret_flag){Val c=eval_expr(n->a);if(S.had_error||!truthy(c))break;eval_stmt(n->b);}return;case NT_RETURN:S.ret_val=n->a>=0?eval_expr(n->a):vundef();S.ret_flag=1;return;case NT_BLOCK:{int a=n->a;while(a>=0&&!S.had_error&&!S.ret_flag){eval_stmt(a);a=S.nodes[a].next;}return;}default:eval_expr(ni);return;}}
void js_init(void){char *p=(char*)&S;for(usize i=0;i<sizeof(S);i++)p[i]=0;S.nn=1;S.depth=0;S.nv[0]=0;}
int js_run(const char *source){if(S.had_error)S.had_error=0;S.ret_flag=0;S.steps=0;int n=slen(source);if(S.codeused+n+2>MAX_CODE){js_write("\n! Error: code arena exhausted\n");return 1;}char *dest=&S.code[S.codeused];for(int i=0;i<=n;i++)dest[i]=source[i];S.codeused+=n+1;int oldnn=S.nn,oldnf=S.nf;S.p=dest;advance();int head=-1,tail=-1;while(S.tk.kind!=TK_EOF&&!S.had_error){int st=parse_stmt();if(st==-1)continue;if(tail<0)head=st;else S.nodes[tail].next=st;tail=st;}if(S.had_error){S.nn=oldnn;S.nf=oldnf;return 1;}int list=new_node(NT_BLOCK);S.nodes[list].a=head;eval_stmt(list);if(S.had_error)return 1;return 0;}
