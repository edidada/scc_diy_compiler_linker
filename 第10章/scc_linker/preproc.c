/* Minimal C preprocessor for SCC: includes, macros, conditionals, line/file. */
#include "scc.h"
#include <stdlib.h>
#include <string.h>

typedef struct PBuf { char *s; int len, cap; } PBuf;
static void pb_init(PBuf *b){ b->len=0; b->cap=64; b->s=malloc(64); b->s[0]=0; }
static void pb_need(PBuf *b,int n){ if(b->len+n+1>b->cap){ while(b->len+n+1>b->cap) b->cap*=2; b->s=realloc(b->s,b->cap);} }
static void pb_ch(PBuf *b,char c){ pb_need(b,1); b->s[b->len++]=c; b->s[b->len]=0; }
static void pb_n(PBuf *b,const char *p,int n){ pb_need(b,n); memcpy(b->s+b->len,p,n); b->len+=n; b->s[b->len]=0; }
static void pb_s(PBuf *b,const char *p){ pb_n(b,p,strlen(p)); }
static char *pb_take(PBuf *b){ char *p=b->s; b->s=NULL; b->len=b->cap=0; return p; }
static char *xstrndup(const char *s,int n){ char *p=malloc(n+1); memcpy(p,s,n); p[n]=0; return p; }
static char *xstrdup(const char *s){ return xstrndup(s,strlen(s)); }

typedef struct Macro {
    char *name; int is_func, variadic, nparams;
    char *params[32];
    char *body;
    struct Macro *next;
} Macro;
static Macro *macros;
static const char *pp_file;
static int pp_line;

static Macro *macro_find(const char *name){
    Macro *m;
    for(m=macros;m;m=m->next) if(!strcmp(m->name,name)) return m;
    return NULL;
}
static void macro_remove(const char *name){
    Macro **p=&macros;
    while(*p){ if(!strcmp((*p)->name,name)){ *p=(*p)->next; return;} p=&(*p)->next; }
}
typedef struct MacroSave { char *name; Macro *saved; struct MacroSave *next; } MacroSave;
static MacroSave *macro_saves;
static Macro *macro_clone(Macro *src){
    Macro *m;
    int i;
    if(!src) return NULL;
    m=malloc(sizeof(Macro)); *m=*src;
    m->name=xstrdup(src->name);
    m->body=xstrdup(src->body);
    for(i=0;i<m->nparams && i<32;i++) m->params[i]=xstrdup(src->params[i]);
    m->next=NULL;
    return m;
}
static void macro_push(const char *name){
    MacroSave *sv=malloc(sizeof(MacroSave));
    sv->name=xstrdup(name);
    sv->saved=macro_clone(macro_find(name));
    sv->next=macro_saves;
    macro_saves=sv;
}
static void macro_pop(const char *name){
    MacroSave **p=&macro_saves;
    while(*p){
        if(!strcmp((*p)->name,name)){
            MacroSave *sv=*p;
            *p=sv->next;
            macro_remove(name);
            if(sv->saved){
                sv->saved->next=macros;
                macros=sv->saved;
            }
            return;
        }
        p=&(*p)->next;
    }
}
static int is_id0(char c){ return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'; }
static int is_idc(char c){ return is_id0(c)||(c>='0'&&c<='9'); }
static char *trim_dup(const char *s,int n){
    while(n>0 && (*s==' '||*s=='\t'||*s=='\r')){s++;n--;}
    while(n>0 && (s[n-1]==' '||s[n-1]=='\t'||s[n-1]=='\r')) n--;
    return xstrndup(s,n);
}

/* Disabled macro names for recursive expansion suppression. */
typedef struct Dis { const char *name; struct Dis *prev; } Dis;
static int dis_has(Dis *d,const char *name){
    for(;d;d=d->prev) if(!strcmp(d->name,name)) return 1;
    return 0;
}

static void expand_to_buf(const char *in, PBuf *out, Dis *dis, int line, const char *file);
static char *concat_strings(const char *s);

static void stringify_arg(PBuf *out,const char *arg){
    const char *s=arg;
    while(*s==' '||*s=='\t') s++;
    int n=strlen(s); while(n>0 && (s[n-1]==' '||s[n-1]=='\t')) n--;
    pb_ch(out,'"');
    int i; for(i=0;i<n;i++){ char c=s[i]; if(c=='"'||c=='\\') pb_ch(out,'\\'); pb_ch(out,c); }
    pb_ch(out,'"');
}

/* Resolve token pasting '##' in an already substituted body. */
static char *resolve_paste(const char *s){
    PBuf b; pb_init(&b); int i=0; int in_s=0,in_c=0,esc=0;
    while(s[i]){
        char c=s[i];
        if(in_s||in_c){ pb_ch(&b,c); if(esc) esc=0; else if(c=='\\') esc=1; else if(in_s&&c=='"') in_s=0; else if(in_c&&c=='\'') in_c=0; i++; continue; }
        if(c=='"'){in_s=1;pb_ch(&b,c);i++;continue;}
        if(c=='\''){in_c=1;pb_ch(&b,c);i++;continue;}
        if(c=='#' && s[i+1]=='#'){
            while(b.len>0 && (b.s[b.len-1]==' '||b.s[b.len-1]=='\t')) b.s[--b.len]=0;
            i+=2; while(s[i]==' '||s[i]=='\t') i++;
            continue;
        }
        pb_ch(&b,c); i++;
    }
    return pb_take(&b);
}

static void expand_to_buf(const char *in, PBuf *out, Dis *dis, int line, const char *file){
    int i=0, n=strlen(in);
    while(i<n){
        char c=in[i];
        if(is_id0(c)){
            int j=i+1; while(j<n && is_idc(in[j])) j++;
            char *id=xstrndup(in+i,j-i);
            if(!strcmp(id,"__LINE__")){ char tmp[32]; sprintf(tmp,"%d",line); pb_s(out,tmp); free(id); i=j; continue; }
            if(!strcmp(id,"__FILE__")){ pb_ch(out,'"'); pb_s(out,file?file:""); pb_ch(out,'"'); free(id); i=j; continue; }
            Macro *m=macro_find(id);
            if(m && !dis_has(dis,id)){
                if(!m->is_func){
                    PBuf eb; pb_init(&eb); Dis nd={id,dis};
                    expand_to_buf(m->body,&eb,&nd,line,file);
                    pb_n(out,eb.s,eb.len); free(eb.s); free(id); i=j; continue;
                } else {
                    int k=j; while(k<n && (in[k]==' '||in[k]=='\t')) k++;
                    if(k<n && in[k]=='('){
                        int p=k+1, depth=1; int in_s=0,in_c=0,esc=0;
                        char *raw[64]; int nraw=0; int start=p;
                        while(p<n && depth>0){
                            char d=in[p];
                            if(in_s||in_c){ if(esc) esc=0; else if(d=='\\') esc=1; else if(in_s&&d=='"') in_s=0; else if(in_c&&d=='\'') in_c=0; p++; continue; }
                            if(d=='"'){in_s=1;p++;continue;}
                            if(d=='\''){in_c=1;p++;continue;}
                            if(d=='(') depth++;
                            else if(d==')'){ depth--; if(depth==0){ if(nraw<64) raw[nraw++]=trim_dup(in+start,p-start); break; } }
                            else if(d==',' && depth==1){ if(nraw<64) raw[nraw++]=trim_dup(in+start,p-start); start=p+1; }
                            p++;
                        }
                        /* Handle zero-parameter invocation Foo(): one empty raw arg. */
                        if(nraw==1 && raw[0][0]==0 && m->nparams==0 && !m->variadic){
                            free(raw[0]); nraw=0;
                        }
                        char *args[64]; int nargs=nraw;
                        int q; for(q=0;q<nargs;q++) args[q]=raw[q];
                        /* Collect variadic tail into __VA_ARGS__ string. */
                        char *va=NULL;
                        if(m->variadic){
                            if(nargs>m->nparams){
                                PBuf vb; pb_init(&vb);
                                for(q=m->nparams;q<nargs;q++){ if(q>m->nparams) pb_ch(&vb,','); pb_s(&vb,args[q]); }
                                va=pb_take(&vb);
                            } else va=xstrdup("");
                        }
                        /* Pre-expand arguments for normal substitution. */
                        char *eargs[64];
                        for(q=0;q<nargs;q++){
                            PBuf ab; pb_init(&ab); expand_to_buf(args[q],&ab,dis,line,file); eargs[q]=pb_take(&ab);
                        }
                        char *eva=NULL;
                        if(m->variadic){ PBuf ab; pb_init(&ab); expand_to_buf(va,&ab,dis,line,file); eva=pb_take(&ab); }
                        /* Substitute body parameters, # and __VA_ARGS__. */
                        PBuf sub; pb_init(&sub);
                        int bi=0, blen=strlen(m->body);
                        while(bi<blen){
                            char bc=m->body[bi];
                            if(bc=='#' && (bi==0||m->body[bi-1]!='#') && m->body[bi+1]!='#'){
                                int q2=bi+1; while(q2<blen && (m->body[q2]==' '||m->body[q2]=='\t')) q2++;
                                if(q2<blen && is_id0(m->body[q2])){
                                    int e2=q2+1; while(e2<blen && is_idc(m->body[e2])) e2++;
                                    char *pn=xstrndup(m->body+q2,e2-q2);
                                    int pi=-1, pj; for(pj=0;pj<m->nparams;pj++) if(!strcmp(m->params[pj],pn)) pi=pj;
                                    if(pi>=0 && pi<nargs){ stringify_arg(&sub,args[pi]); bi=e2; free(pn); continue; }
                                    free(pn);
                                }
                            }
                            if(is_id0(bc)){
                                int e2=bi+1; while(e2<blen && is_idc(m->body[e2])) e2++;
                                char *bn=xstrndup(m->body+bi,e2-bi);
                                if(!strcmp(bn,"__VA_ARGS__") && m->variadic){ pb_s(&sub,eva?eva:""); bi=e2; free(bn); continue; }
                                int pi=-1,pj; for(pj=0;pj<m->nparams;pj++) if(!strcmp(m->params[pj],bn)) pi=pj;
                                if(pi>=0){
                                    int ispaste=0;
                                    int l=bi-1; while(l>=0 && (m->body[l]==' '||m->body[l]=='\t')) l--;
                                    if(l>=1 && m->body[l]=='#' && m->body[l-1]=='#') ispaste=1;
                                    int r=e2; while(r<blen && (m->body[r]==' '||m->body[r]=='\t')) r++;
                                    if(r+1<blen && m->body[r]=='#' && m->body[r+1]=='#') ispaste=1;
                                    if(ispaste) pb_s(&sub, pi<nargs?args[pi]:"");
                                    else pb_s(&sub, pi<nargs?eargs[pi]:"");
                                    bi=e2; free(bn); continue;
                                }
                                pb_n(&sub,bn,e2-bi); bi=e2; free(bn); continue;
                            }
                            pb_ch(&sub,bc); bi++;
                        }
                        char *pasted=resolve_paste(sub.s);
                        PBuf rb; pb_init(&rb); Dis nd={id,dis};
                        expand_to_buf(pasted,&rb,&nd,line,file);
                        pb_n(out,rb.s,rb.len); free(rb.s); free(pasted);
                        pb_init(&sub); free(sub.s);
                        for(q=0;q<nraw;q++) free(raw[q]);
                        for(q=0;q<nargs;q++) free(eargs[q]);
                        free(va); free(eva); free(id);
                        i=p+1; continue;
                    }
                }
            }
            pb_n(out,id,strlen(id)); free(id); i=j; continue;
        }
        if(c=='"' || c=='\''){
            char q=c; pb_ch(out,c); i++;
            while(i<n){ char d=in[i]; pb_ch(out,d); i++; if(d=='\\'&&i<n){ pb_ch(out,in[i]); i++; } else if(d==q) break; }
            continue;
        }
        pb_ch(out,c); i++;
    }
}

/* ---------------- #if expression evaluator ---------------- */
typedef struct PExpr { const char *s; int pos; int err; } PExpr;
static void pe_skip(PExpr *e){ while(e->s[e->pos]==' '||e->s[e->pos]=='\t') e->pos++; }
static int pe_peek(PExpr *e){ pe_skip(e); return e->s[e->pos]; }
static int pe_match(PExpr *e,const char *op){
    pe_skip(e); int n=strlen(op);
    if(!strncmp(e->s+e->pos,op,n)){ e->pos+=n; return 1; }
    return 0;
}
static long long pe_cond(PExpr *e);
static long long pe_unary(PExpr *e){
    pe_skip(e); char c=e->s[e->pos];
    if(c=='+'){e->pos++;return pe_unary(e);}
    if(c=='-'){e->pos++;return -pe_unary(e);}
    if(c=='!'){e->pos++;return !pe_unary(e);}
    if(c=='~'){e->pos++;return ~pe_unary(e);}
    if(c=='('){ e->pos++; long long v=pe_cond(e); pe_match(e,")"); return v; }
    if(c=='\''){ e->pos++; int v; if(e->s[e->pos]=='\\'){e->pos++; char t=e->s[e->pos++]; v=(t=='n')?'\n':(t=='t')?'\t':t;} else v=(unsigned char)e->s[e->pos++]; if(e->s[e->pos]=='\'') e->pos++; return v; }
    if(c>='0'&&c<='9'){
        const char *q=e->s+e->pos; int base=10; long long v=0;
        if(q[0]=='0' && (q[1]=='x'||q[1]=='X')){ base=16; q+=2; }
        else if(q[0]=='0'){ base=8; q+=1; }
        for(;;){
            int d;
            if(*q>='0'&&*q<='9') d=*q-'0';
            else if(*q>='a'&&*q<='f') d=*q-'a'+10;
            else if(*q>='A'&&*q<='F') d=*q-'A'+10;
            else break;
            if(d>=base) break;
            v=v*base+d; q++;
        }
        while(*q=='u'||*q=='U'||*q=='l'||*q=='L') q++;
        e->pos=q-e->s;
        return v;
    }
    if(is_id0(c)){
        int st=e->pos; while(is_idc(e->s[e->pos])) e->pos++;
        (void)st; return 0; /* undefined identifiers are 0 */
    }
    e->err=1; return 0;
}
static long long pe_mul(PExpr *e){ long long v=pe_unary(e); for(;;){ if(pe_match(e,"*")) v*=pe_unary(e); else if(pe_match(e,"/")){ long long r=pe_unary(e); if(r) v/=r; else {e->err=1;v=0;} } else if(pe_match(e,"%")){ long long r=pe_unary(e); if(r) v%=r; else {e->err=1;v=0;} } else break; } return v; }
static long long pe_add(PExpr *e){ long long v=pe_mul(e); for(;;){ if(pe_match(e,"+")) v+=pe_mul(e); else if(pe_match(e,"-")) v-=pe_mul(e); else break; } return v; }
static long long pe_shift(PExpr *e){ long long v=pe_add(e); for(;;){ if(pe_match(e,"<<")) v<<=pe_add(e); else if(pe_match(e,">>")) v>>=pe_add(e); else break; } return v; }
static long long pe_rel(PExpr *e){ long long v=pe_shift(e); for(;;){ if(pe_match(e,"<=")) v=v<=pe_shift(e); else if(pe_match(e,">=")) v=v>=pe_shift(e); else if(pe_match(e,"<")) v=v<pe_shift(e); else if(pe_match(e,">")) v=v>pe_shift(e); else break; } return v; }
static long long pe_eq(PExpr *e){ long long v=pe_rel(e); for(;;){ if(pe_match(e,"==")) v=v==pe_rel(e); else if(pe_match(e,"!=")) v=v!=pe_rel(e); else break; } return v; }
static long long pe_band(PExpr *e){ long long v=pe_eq(e); for(;;){ pe_skip(e); if(e->s[e->pos]=='&' && e->s[e->pos+1]!='&'){ e->pos++; v&=pe_eq(e); } else break; } return v; }
static long long pe_bxor(PExpr *e){ long long v=pe_band(e); while(pe_match(e,"^")) v^=pe_band(e); return v; }
static long long pe_bor(PExpr *e){ long long v=pe_bxor(e); for(;;){ pe_skip(e); if(e->s[e->pos]=='|' && e->s[e->pos+1]!='|'){ e->pos++; v|=pe_bxor(e); } else break; } return v; }
static long long pe_land(PExpr *e){ long long v=pe_bor(e); for(;;){ pe_skip(e); if(e->s[e->pos]=='&'&&e->s[e->pos+1]=='&'){ e->pos+=2; pe_skip(e); int save=e->pos; if(!v){ /* parse skipping without eval: still evaluate to locate, but avoid error via special? simple recursive eval with err suppressed */ int old=e->err; long long x=pe_bor(e); (void)x; e->err=old; v=0; } else { long long r=pe_bor(e); v=(v&&r); } } else break; } return v; }
static long long pe_lor(PExpr *e){ long long v=pe_land(e); for(;;){ pe_skip(e); if(e->s[e->pos]=='|'&&e->s[e->pos+1]=='|'){ e->pos+=2; if(v){ int old=e->err; long long x=pe_land(e); (void)x; e->err=old; v=1; } else { long long r=pe_land(e); v=(v||r); } } else break; } return v; }
static long long pe_cond(PExpr *e){ long long c=pe_lor(e); pe_skip(e); if(e->s[e->pos]=='?'){ e->pos++; if(c){ long long a=pe_cond(e); pe_match(e,":"); int old=e->err; long long b=pe_cond(e); (void)b; e->err=old; return a; } else { int old=e->err; long long a=pe_cond(e); (void)a; e->err=old; pe_match(e,":"); return pe_cond(e); } } return c; }

/* Replace defined X / defined(X), then expand macros, then evaluate. */
static char *prepare_if_expr(const char *expr,int line,const char *file){
    PBuf pre; pb_init(&pre); int i=0,n=strlen(expr);
    while(i<n){
        if(is_id0(expr[i])){
            int j=i+1; while(j<n&&is_idc(expr[j])) j++;
            char *id=xstrndup(expr+i,j-i);
            if(!strcmp(id,"defined")){
                int k=j; while(k<n&&(expr[k]==' '||expr[k]=='\t')) k++;
                int paren=0; if(k<n&&expr[k]=='('){paren=1;k++;while(k<n&&(expr[k]==' '||expr[k]=='\t'))k++;}
                int a=k; while(k<n&&is_idc(expr[k])) k++;
                char *nm=xstrndup(expr+a,k-a);
                int val=macro_find(nm)!=NULL || !strcmp(nm,"__LINE__") || !strcmp(nm,"__FILE__");
                free(nm);
                if(paren){ while(k<n&&(expr[k]==' '||expr[k]=='\t'))k++; if(k<n&&expr[k]==')')k++; }
                pb_ch(&pre,val?'1':'0'); i=k; free(id); continue;
            }
            pb_n(&pre,id,j-i); i=j; free(id); continue;
        }
        pb_ch(&pre,expr[i]); i++;
    }
    PBuf ex; pb_init(&ex); expand_to_buf(pre.s,&ex,NULL,line,file);
    char *res=pb_take(&ex); free(pre.s); return res;
}
static long long eval_if(const char *expr,int line,const char *file){
    char *e=prepare_if_expr(expr,line,file);
    PExpr pe={e,0,0}; long long v=pe_cond(&pe);
    free(e); return v;
}

/* ---------------- input and directives ---------------- */
typedef struct Cond { int parent_ok, active, seen_true, seen_else; } Cond;
typedef struct PP { FILE *out; int depth; } PP;

static char *read_all(const char *path){
    FILE *f=fopen(path,"rb"); if(!f) return NULL;
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    char *buf=malloc(sz+1); int n=fread(buf,1,sz,f); buf[n]=0; fclose(f);
    return buf;
}

/* Remove backslash-newline and comments, normalize to LF. */
static char *clean_source(const char *raw){
    PBuf b; pb_init(&b); int i=0;
    while(raw[i]){
        if(raw[i]=='\\' && (raw[i+1]=='\n' || (raw[i+1]=='\r'&&raw[i+2]=='\n'))){
            i++; if(raw[i]=='\r') i++; i++; continue;
        }
        pb_ch(&b,raw[i]); i++;
    }
    char *s=b.s; int n=b.len; PBuf o; pb_init(&o);
    int in_s=0,in_c=0,in_block=0,in_line=0,esc=0;
    for(i=0;i<n;i++){
        char c=s[i], d=i+1<n?s[i+1]:0;
        if(in_block){ if(c=='*'&&d=='/'){in_block=0;i++;pb_s(&o,"  ");} else if(c=='\n') pb_ch(&o,'\n'); else pb_ch(&o,' '); continue; }
        if(in_line){ if(c=='\n'){in_line=0;pb_ch(&o,'\n');} else pb_ch(&o,' '); continue; }
        if(in_s||in_c){ pb_ch(&o,c); if(esc) esc=0; else if(c=='\\') esc=1; else if(in_s&&c=='"') in_s=0; else if(in_c&&c=='\'') in_c=0; continue; }
        if(c=='"'){in_s=1;pb_ch(&o,c);continue;}
        if(c=='\''){in_c=1;pb_ch(&o,c);continue;}
        if(c=='/'&&d=='*'){in_block=1;i++;continue;}
        if(c=='/'&&d=='/'){in_line=1;i++;continue;}
        pb_ch(&o,c);
    }
    free(s); return pb_take(&o);
}

static const char *builtin_header(const char *name){
    if(!strcmp(name,"stdio.h")) return
        "#define NULL 0\n#define EOF (-1)\n"
        "typedef struct FILE FILE;\n"
        "int printf(char *fmt, ...);\nint sprintf(char *s, char *fmt, ...);\n"
        "int puts(char *s);\nint putchar(int c);\nint getchar();\n"
        "FILE *fopen(char *p, char *m);\nint fclose(FILE *f);\n"
        "int fwrite(char *p, int s, int n, FILE *f);\nint fread(char *p, int s, int n, FILE *f);\n"
        "int fprintf(FILE *f, char *fmt, ...);\nint fgetc(FILE *f);\nint fputc(int c, FILE *f);\nint getc(FILE *f);\nchar *fgets(char *s, int n, FILE *f);\n"
        "extern FILE *stdout;\n";
    if(!strcmp(name,"stdlib.h")) return
        "#define NULL 0\n#define EXIT_SUCCESS 0\n#define EXIT_FAILURE 1\n"
        "int abs(int x);\nint atoi(char *s);\nvoid *malloc(int n);\nvoid *calloc(int n, int m);\nvoid free(void *p);\nvoid exit(int c);\n";
    if(!strcmp(name,"string.h")) return
        "int strlen(char *s);\nint strcmp(char *a, char *b);\nchar *strcpy(char *d, char *s);\nvoid *memset(void *p, int c, int n);\n"
        "char *strncpy(char *d, char *s, int n);\nchar *strcat(char *d, char *s);\nint strncmp(char *a, char *b, int n);\n"
        "char *strchr(char *s, int c);\nchar *strrchr(char *s, int c);\nchar *strstr(char *h, char *n);\n";
    if(!strcmp(name,"stdint.h")) return
        "#define int8_t char\n#define int16_t short\n#define int32_t int\n#define int64_t long\n#define intptr_t long\n#define size_t long\n#define uint8_t int\n#define uint16_t int\n#define uint32_t int\n#define uint64_t long\n";
    if(!strcmp(name,"stddef.h")) return "#define NULL 0\n#define size_t long\n";
    if(!strcmp(name,"stdarg.h")) return "#define va_list char *\n";
    if(!strcmp(name,"limits.h")) return "#define CHAR_BIT 8\n#define INT_MAX 2147483647\n#define INT_MIN (-2147483647-1)\n";
    if(!strcmp(name,"stdbool.h")) return "#define bool int\n#define true 1\n#define false 0\n";
    if(!strcmp(name,"ctype.h")) return "int isdigit(int c);\nint isalpha(int c);\nint isspace(int c);\n";
    if(!strcmp(name,"math.h")) return "int abs(int x);\n";
    if(!strcmp(name,"wchar.h")) return "#define wchar_t int\n";
    if(!strcmp(name,"assert.h")) return "#define assert(x) 0\n";
    return NULL;
}

static void define_macro(const char *rest,int line,const char *file){
    const char *p=rest;
    while(*p==' '||*p=='\t') p++;
    const char *st=p; while(is_idc(*p)) p++;
    if(p==st) { pp_line=line; error("宏定义缺少名字"); return; }
    char *name=xstrndup(st,p-st);
    Macro *m=malloc(sizeof(Macro)); memset(m,0,sizeof(Macro)); m->name=name;
    if(*p=='('){
        m->is_func=1; p++;
        while(*p && *p!=')'){
            while(*p==' '||*p=='\t') p++;
            if(*p==')') break;
            const char *a=p; while(*p && *p!=',' && *p!=')') p++;
            char *par=trim_dup(a,p-a);
            if(!strcmp(par,"...")){ m->variadic=1; free(par); }
            else if(strlen(par)>3 && !strcmp(par+strlen(par)-3,"...")){
                par[strlen(par)-3]=0; m->variadic=1;
                if(m->nparams<32) m->params[m->nparams++]=par; else free(par);
            } else if(*par) { if(m->nparams<32) m->params[m->nparams++]=par; else free(par); }
            else free(par);
            if(*p==',') p++;
        }
        if(*p==')') p++;
    }
    while(*p==' '||*p=='\t') p++;
    m->body=trim_dup(p,strlen(p));
    Macro *old=macro_find(name);
    if(old){ /* replace existing definition */
        Macro **pm=&macros;
        while(*pm && *pm!=old) pm=&(*pm)->next;
        m->next=old->next; *pm=m;
    } else { m->next=macros; macros=m; }
}

static void process_file(const char *path,FILE *out,int depth,const char *display);

/* Forward processor for text: shared by files and builtin headers. */
static void process_text(const char *text, FILE *out, const char *display, int depth);

static void process_file(const char *path,FILE *out,int depth,const char *display){
    char *raw=read_all(path);
    if(!raw){ pp_file=display; error("无法打开头文件:%s",path); return; }
    char *clean=clean_source(raw); free(raw);
    process_text(clean,out,display,depth);
    free(clean);
}

static int find_and_process_include(const char *inc, const char *curfile, FILE *out, int depth){
    const char *bh=builtin_header(inc);
    if(bh){ process_text(bh,out,inc,depth+1); return 1; }
    if(curfile && inc[0]!='<'){
        char path[1024]; const char *slash=strrchr(curfile,'/'); const char *bs=strrchr(curfile,'\\');
        const char *sep=slash>bs?slash:bs;
        if(sep){ int dl=sep-curfile+1; if(dl+(int)strlen(inc)+1<(int)sizeof(path)){ memcpy(path,curfile,dl); strcpy(path+dl,inc); } else path[0]=0; }
        else strcpy(path,inc);
        FILE *f=fopen(path,"rb");
        if(f){ fclose(f); process_file(path,out,depth+1,path); return 1; }
    }
    return 0;
}

static void process_text(const char *text, FILE *out, const char *display, int depth){
    if(depth>32){ pp_file=display; error("头文件包含层次过深"); return; }
    Cond stack[64]; int sp=0; int active=1; int logical_line=1;
    const char *prev_file=pp_file; pp_file=display;
    const char *p=text;
    int guard=0;
    while(*p || guard==0){
        guard=1;
        PBuf lb; pb_init(&lb);
        int span_s=0, span_c=0, span_esc=0;
        for(;;){
            const char *line=p; while(*p && *p!='\n') p++;
            int len=p-line; int li;
            if(len>0 && line[len-1]=='\r') len--;
            for(li=0;li<len;li++){
                char cc=line[li]; pb_ch(&lb,cc);
                if(span_s||span_c){
                    if(span_esc) span_esc=0;
                    else if(cc=='\\') span_esc=1;
                    else if(span_s&&cc=='"') span_s=0;
                    else if(span_c&&cc=='\'') span_c=0;
                } else {
                    if(cc=='"') span_s=1;
                    else if(cc=='\'') span_c=1;
                }
            }
            if(*p=='\n') p++;
            if(span_s||span_c){ pb_ch(&lb,' '); if(!*p) break; continue; }
            break;
        }
        char *ln=pb_take(&lb);
        int cur_active=active;
        /* Skip leading whitespace */
        char *q=ln; while(*q==' '||*q=='\t'||*q=='\r') q++;
        if(*q=='#'){
            q++;
            while(*q==' '||*q=='\t') q++;
            char *dn=q; while(is_idc(*q)) q++;
            char dsave=*q; *q=0; char *dir=dn; q += dsave?1:0;
            char *rest=q; while(*rest==' '||*rest=='\t') rest++;
            /* trim trailing */
            int rl=strlen(rest); while(rl>0 && (rest[rl-1]=='\r'||rest[rl-1]==' '||rest[rl-1]=='\t')) rest[--rl]=0;
            if(!strcmp(dir,"if") || !strcmp(dir,"ifdef") || !strcmp(dir,"ifndef")){
                int parent=active, cond=0;
                if(parent){
                    if(!strcmp(dir,"if")) cond=eval_if(rest,logical_line,display);
                    else if(!strcmp(dir,"ifdef")){
                        char *r=rest; int a=0; while(r[a]&&is_idc(r[a])) a++; char *nm=xstrndup(r,a); cond=macro_find(nm)!=NULL; free(nm);
                    } else {
                        char *r=rest; int a=0; while(r[a]&&is_idc(r[a])) a++; char *nm=xstrndup(r,a); cond=macro_find(nm)==NULL; free(nm);
                    }
                }
                if(sp>=64) { pp_file=display; pp_line=logical_line; error("条件编译嵌套过深"); }
                stack[sp].parent_ok=parent; stack[sp].active=parent&&cond; stack[sp].seen_true=parent&&cond; stack[sp].seen_else=0; sp++;
                active=stack[sp-1].active;
                fputs("\r\n",out);
            } else if(!strcmp(dir,"elif")){
                if(sp==0){ pp_file=display; pp_line=logical_line; error("#elif 没有匹配的 #if"); }
                Cond *c=&stack[sp-1];
                if(c->parent_ok && !c->seen_true && !c->seen_else){
                    int v=eval_if(rest,logical_line,display);
                    c->active=v!=0;
                    if(v) c->seen_true=1;
                } else c->active=0;
                active=c->active; fputs("\r\n",out);
            } else if(!strcmp(dir,"else")){
                if(sp==0){ pp_file=display; pp_line=logical_line; error("#else 没有匹配的 #if"); }
                Cond *c=&stack[sp-1];
                if(c->seen_else){ pp_file=display; pp_line=logical_line; error("重复的 #else"); }
                c->active=c->parent_ok && !c->seen_true;
                c->seen_else=1; c->seen_true=1; active=c->active; fputs("\r\n",out);
            } else if(!strcmp(dir,"endif")){
                if(sp==0){ pp_file=display; pp_line=logical_line; error("#endif 没有匹配的 #if"); }
                sp--; active=sp?stack[sp-1].active:1; fputs("\r\n",out);
            } else if(cur_active){
                if(!strcmp(dir,"define")){
                    define_macro(rest,logical_line,display);
                    fputs("\r\n",out);
                } else if(!strcmp(dir,"undef")){
                    int a=0; while(rest[a]&&is_idc(rest[a])) a++;
                    char *nm=xstrndup(rest,a); macro_remove(nm); free(nm);
                    fputs("\r\n",out);
                } else if(!strcmp(dir,"include")){
                    PBuf ex; pb_init(&ex); expand_to_buf(rest,&ex,NULL,logical_line,display);
                    char *s=ex.s; while(*s==' '||*s=='\t') s++;
                    char *inc=NULL;
                    if(*s=='<' || *s=='"'){
                        char close=*s=='<'?'>':'"'; s++;
                        char *e=strchr(s,close); if(e) inc=xstrndup(s,e-s);
                    }
                    if(!inc) { pp_file=display; pp_line=logical_line; error("#include 格式错误"); }
                    else if(!find_and_process_include(inc,display,out,depth)){ pp_file=display; pp_line=logical_line; error("找不到头文件:%s",inc); }
                    free(inc); free(ex.s);
                    fputs("\r\n",out);
                } else if(!strcmp(dir,"error")){
                    pp_file=display; pp_line=logical_line; error("#error %s",rest);
                } else if(!strcmp(dir,"line")){
                    PBuf ex; pb_init(&ex); expand_to_buf(rest,&ex,NULL,logical_line,display);
                    int newline=atoi(ex.s);
                    free(ex.s);
                    if(newline>0) logical_line=newline-1;
                    fputs("\r\n",out);
                } else if(!strcmp(dir,"pragma")){
                    char *pr=rest;
                    while(*pr==' '||*pr=='\t') pr++;
                    if(!strncmp(pr,"push_macro",10) || !strncmp(pr,"pop_macro",9)){
                        int is_push=!strncmp(pr,"push_macro",10);
                        char *q=strchr(pr,'"');
                        if(!q) q=strchr(pr,'\'');
                        if(q){
                            char quote=*q++; char *e=strchr(q,quote);
                            if(e && e>q){
                                char *nm=xstrndup(q,e-q);
                                if(is_push) macro_push(nm); else macro_pop(nm);
                                free(nm);
                            }
                        }
                    }
                    fputs("\r\n",out);
                } else {
                    pp_file=display; pp_line=logical_line; error("暂不支持的预处理指令:#%s",dir);
                }
            } else {
                fputs("\r\n",out);
            }
        } else if(cur_active){
            PBuf ex; pb_init(&ex); expand_to_buf(ln,&ex,NULL,logical_line,display);
            char *merged=concat_strings(ex.s);
            fwrite(merged,1,strlen(merged),out); fputs("\r\n",out); free(merged); free(ex.s);
        } else {
            fputs("\r\n",out);
        }
        free(ln);
        logical_line++;
    }
    pp_file=prev_file;
}


/* Concatenate adjacent string literals (C translation phase 6). */
static char *concat_strings(const char *s){
    PBuf out; pb_init(&out); int i=0,n=strlen(s);
    while(i<n){
        if(s[i]=='\''){
            pb_ch(&out,s[i++]);
            while(i<n){ pb_ch(&out,s[i]); if(s[i]=='\\'&&i+1<n){i++;pb_ch(&out,s[i]);} else if(s[i]=='\''){i++;break;} i++; }
            continue;
        }
        if(s[i]=='"'){
            PBuf inner; pb_init(&inner); int j=i+1;
            for(;;){
                int k=j; if(k>=n) break;
                if(s[k]=='"'){ j=k+1; break; }
                if(s[k]=='\\' && k+1<n){ pb_ch(&inner,s[k]); pb_ch(&inner,s[k+1]); j=k+2; }
                else { pb_ch(&inner,s[k]); j=k+1; }
            }
            /* Look ahead for another adjacent string literal. */
            int m=j;
            for(;;){
                while(m<n && (s[m]==' '||s[m]=='\t')) m++;
                if(m<n && s[m]=='"'){
                    j=m+1;
                    for(;;){
                        int k=j; if(k>=n) break;
                        if(s[k]=='"'){ j=k+1; break; }
                        if(s[k]=='\\' && k+1<n){ pb_ch(&inner,s[k]); pb_ch(&inner,s[k+1]); j=k+2; }
                        else { pb_ch(&inner,s[k]); j=k+1; }
                    }
                    m=j;
                } else break;
            }
            pb_ch(&out,'"'); pb_n(&out,inner.s,inner.len); pb_ch(&out,'"');
            free(inner.s); i=j; continue;
        }
        pb_ch(&out,s[i++]);
    }
    return pb_take(&out);
}

/* Open fname, preprocess it, and return a rewound temp stream for the lexer. */
FILE *preprocess_open(const char *fname){
    char *raw;
    define_macro("__LP64__ 1", 1, "<builtin>");
    define_macro("__x86_64__ 1", 1, "<builtin>");
    define_macro("__linux__ 1", 1, "<builtin>");
    raw=read_all(fname);
    if(!raw){ printf("cannot open SC source file"); return NULL; }
    char *clean=clean_source(raw); free(raw);
    FILE *out=tmpfile();
    if(!out){ free(clean); return NULL; }
    line_num=1;
    process_text(clean,out,fname,0);
    free(clean);
    rewind(out);
    return out;
}
