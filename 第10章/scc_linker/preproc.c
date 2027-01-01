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
    char *variadic_name;
    char *params[32];
    char *body;
    struct Macro *next;
} Macro;
static Macro *macros;
static const char *pp_file;
static int pp_line;
static int pp_counter;

#define MAX_ONCE_FILES 128
static char *once_files[MAX_ONCE_FILES];
static int once_count;

static void normalize_path(const char *in, char *out, int cap){
    const char *segs[256]; int lens[256]; int nseg=0, abs=0, pos=0, i, j;
    const char *p=in;
    if(*p=='/' || *p=='\\'){ abs=1; p++; }
    while(*p){
        while(*p=='/' || *p=='\\') p++;
        if(!*p) break;
        const char *st=p; while(*p && *p!='/' && *p!='\\') p++;
        int len=(int)(p-st);
        if(len==1 && st[0]=='.') continue;
        if(len==2 && st[0]=='.' && st[1]=='.'){ if(nseg>0){ nseg--; continue; } }
        if(nseg<256){ segs[nseg]=st; lens[nseg]=len; nseg++; }
    }
    if(abs && pos<cap-1) out[pos++]='/';
    for(i=0;i<nseg;i++){
        if(i && pos<cap-1) out[pos++]='/';
        for(j=0;j<lens[i] && pos<cap-1;j++) out[pos++]=segs[i][j];
    }
    if(pos>=cap) pos=cap-1;
    out[pos]=0;
}

static int once_has(const char *path){
    char norm[1024]; int i; normalize_path(path,norm,sizeof(norm));
    for(i=0;i<once_count;i++) if(!strcmp(once_files[i],norm)) return 1;
    return 0;
}

static void once_add(const char *path){
    char norm[1024]; int i; normalize_path(path,norm,sizeof(norm));
    for(i=0;i<once_count;i++) if(!strcmp(once_files[i],norm)) return;
    if(once_count<MAX_ONCE_FILES) once_files[once_count++]=xstrdup(norm);
}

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
    m->variadic_name=src->variadic_name?xstrdup(src->variadic_name):NULL;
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
static int is_id0(char c){ return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||c=='$'; }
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
static Dis *dis_add(Dis *d,const char *name){
    if(!name) return d;
    Dis *n=malloc(sizeof(Dis)); n->name=name; n->prev=d; return n;
}
static Dis *dis_union(Dis *a,Dis *b){
    for(;b;b=b->prev) if(!dis_has(a,b->name)) a=dis_add(a,b->name);
    return a;
}
static Dis *dis_inter(Dis *a,Dis *b){
    Dis *r=NULL;
    for(;a;a=a->prev) if(dis_has(b,a->name)) r=dis_add(r,a->name);
    return r;
}

typedef struct Tok { char *text; Dis *dis; } Tok;
typedef struct TokVec { Tok *a; int n, cap; } TokVec;
static void tv_init(TokVec *v){ v->a=NULL; v->n=v->cap=0; }
static void tv_push(TokVec *v,Tok t){
    if(v->n>=v->cap){ v->cap=v->cap?v->cap*2:16; v->a=realloc(v->a,sizeof(Tok)*v->cap); }
    v->a[v->n++]=t;
}
static Tok tok_make(const char *s,const char *e,Dis *dis){ Tok t; t.text=xstrndup(s,(int)(e-s)); t.dis=dis; return t; }
static Tok tok_text(const char *s,Dis *dis){ Tok t; t.text=xstrdup(s); t.dis=dis; return t; }
static void tv_append(TokVec *v,const TokVec *src,Dis *dis){
    int k; for(k=0;k<src->n;k++){ Tok t; t.text=xstrdup(src->a[k].text); t.dis=dis?dis:src->a[k].dis; tv_push(v,t); }
}
static void tv_free_tokens(TokVec *v){ int k; for(k=0;k<v->n;k++) free(v->a[k].text); free(v->a); v->a=NULL; v->n=v->cap=0; }
static int is_quote_start(char c){ return c=='"'||c=='\''; }
static const char *puncts3[]={"...","<<=",">>=",NULL};
static const char *puncts2[]={"##","<<",">>","<=",">=","==","!=","&&","||","++","--","->","+=","-=","*=","/=","%=","&=","|=","^=",NULL};

/* Tokenize a preprocessor line into preprocessing tokens. */
static TokVec tokenize_pp(const char *s,Dis *dis){
    TokVec v; tv_init(&v); int i=0;
    while(s[i]){
        char c=s[i];
        if(c==' '||c=='\t'||c=='\r'||c=='\n'){ i++; continue; }
        int st=i;
        if(is_id0(c)){
            i++; while(is_idc(s[i])) i++;
            int len=i-st;
            int ispref=(len==1 && (s[st]=='L'||s[st]=='u'||s[st]=='U')) || (len==2 && s[st]=='u' && s[st+1]=='8');
            if(ispref && is_quote_start(s[i])){
                char q=s[i++];
                while(s[i]){ if(s[i]=='\\' && s[i+1]){ i+=2; continue; } if(s[i]==q){ i++; break; } i++; }
            }
            tv_push(&v,tok_make(s+st,s+i,dis)); continue;
        }
        if((c>='0'&&c<='9') || (c=='.' && s[i+1]>='0'&&s[i+1]<='9')){
            i++;
            while(s[i]){
                char d=s[i];
                if(is_idc(d)||d=='.'){
                    i++;
                    if(d=='e'||d=='E'||d=='p'||d=='P'){
                        if(s[i]=='+'||s[i]=='-') i++;
                    }
                } else break;
            }
            tv_push(&v,tok_make(s+st,s+i,dis)); continue;
        }
        if(is_quote_start(c)){
            char q=c; i++;
            while(s[i]){ if(s[i]=='\\' && s[i+1]){ i+=2; continue; } if(s[i]==q){ i++; break; } i++; }
            tv_push(&v,tok_make(s+st,s+i,dis)); continue;
        }
        int matched=0, k;
        for(k=0;puncts3[k];k++){ if(!strncmp(s+i,puncts3[k],3)){ i+=3; tv_push(&v,tok_make(s+st,s+i,dis)); matched=1; break; } }
        if(matched) continue;
        for(k=0;puncts2[k];k++){ if(!strncmp(s+i,puncts2[k],2)){ i+=2; tv_push(&v,tok_make(s+st,s+i,dis)); matched=1; break; } }
        if(matched) continue;
        i++;
        tv_push(&v,tok_make(s+st,s+i,dis));
    }
    return v;
}

static char *stringify_tokens(const TokVec *arg){
    PBuf b; pb_init(&b); pb_ch(&b,'"');
    int k; for(k=0;k<arg->n;k++){
        if(k) pb_ch(&b,' ');
        const char *t=arg->a[k].text; int j;
        for(j=0;t[j];j++){ char c=t[j]; if(c=='"'||c=='\\') pb_ch(&b,'\\'); pb_ch(&b,c); }
    }
    pb_ch(&b,'"'); return pb_take(&b);
}

static const char *builtin_header(const char *name);
static int resolve_include_path(const char *inc, const char *curfile, char *out, int cap);

static void expand_macro_body(TokVec *out, Macro *m, TokVec *raw, TokVec *expanded,
                              TokVec *va_raw, TokVec *va_exp, Dis *base, int line, const char *file);
static void expand_nodes(void *headptr, int line, const char *file);
static void expand_tokvec(TokVec *v, int line, const char *file);

static int find_param(Macro *m,const char *name){
    int p; for(p=0;p<m->nparams;p++) if(!strcmp(m->params[p],name)) return p;
    return -1;
}

typedef struct TokNode { char *text; Dis *dis; struct TokNode *next; } TokNode;
static TokNode *tn_make(const char *text, Dis *dis){
    TokNode *n=malloc(sizeof(TokNode)); n->text=xstrdup(text?text:""); n->dis=dis; n->next=NULL; return n;
}
static void tn_free_list(TokNode *n){
    while(n){ TokNode *nx=n->next; free(n->text); free(n); n=nx; }
}
static void expand_nodes(void *headptr, int line, const char *file){
    TokNode **head=(TokNode**)headptr;
    TokNode **link=head;
    while(*link){
        TokNode *node=*link;
        const char *txt=node->text;
        if(is_id0(txt[0])){
            if(!strcmp(txt,"__LINE__")){
                char tmp[32]; sprintf(tmp,"%d",line); free(node->text); node->text=xstrdup(tmp);
                link=&node->next; continue;
            }
            if(!strcmp(txt,"__FILE__")){
                PBuf fb; pb_init(&fb); pb_ch(&fb,'"'); pb_s(&fb,file?file:""); pb_ch(&fb,'"');
                free(node->text); node->text=pb_take(&fb); link=&node->next; continue;
            }
            if(!strcmp(txt,"__COUNTER__")){
                char tmp[32]; sprintf(tmp,"%d",pp_counter++); free(node->text); node->text=xstrdup(tmp);
                link=&node->next; continue;
            }
            Macro *m=macro_find(txt);
            if(m && !dis_has(node->dis,txt)){
                if(!m->is_func){
                    Dis *base=dis_add(node->dis,m->name);
                    TokVec bt=tokenize_pp(m->body,base);
                    TokNode *rep=NULL, **rt=&rep; int k;
                    for(k=0;k<bt.n;k++){ TokNode *nn=tn_make(bt.a[k].text,base); *rt=nn; rt=&nn->next; }
                    tv_free_tokens(&bt);
                    *rt=node->next; *link=rep;
                    free(node->text); free(node);
                    continue;
                }
                if(node->next && !strcmp(node->next->text,"(")){
                    TokNode *open=node->next;
                    TokVec raw[64]; int k; for(k=0;k<64;k++) tv_init(&raw[k]);
                    int nargs=0; TokVec cur; tv_init(&cur);
                    int depth=1; TokNode *p=open->next; TokNode *close=NULL;
                    while(p){
                        const char *ct=p->text;
                        if(!strcmp(ct,"(")){ depth++; tv_push(&cur,tok_text(ct,p->dis)); p=p->next; continue; }
                        if(!strcmp(ct,")")){
                            depth--;
                            if(depth==0){ close=p; break; }
                            tv_push(&cur,tok_text(ct,p->dis)); p=p->next; continue;
                        }
                        if(!strcmp(ct,",") && depth==1){
                            if(nargs<64){ raw[nargs++]=cur; tv_init(&cur); }
                            p=p->next; continue;
                        }
                        tv_push(&cur,tok_text(ct,p->dis)); p=p->next;
                    }
                    if(!close){
                        tv_free_tokens(&cur); for(k=0;k<64;k++) tv_free_tokens(&raw[k]);
                        link=&node->next; continue;
                    }
                    if(nargs<64) raw[nargs++]=cur; tv_init(&cur);
                    if(nargs==1 && raw[0].n==0 && m->nparams==0 && !m->variadic){ nargs=0; }
                    TokVec va; tv_init(&va);
                    if(m->variadic && nargs>m->nparams){
                        int q; for(q=m->nparams;q<nargs;q++){
                            if(q>m->nparams) tv_push(&va,tok_text(",",NULL));
                            tv_append(&va,&raw[q],NULL);
                        }
                    }
                    TokVec exp[64]; for(k=0;k<64;k++){
                        tv_init(&exp[k]);
                        if(k<nargs){ tv_append(&exp[k],&raw[k],NULL); expand_tokvec(&exp[k],line,file); }
                    }
                    TokVec va_exp; tv_init(&va_exp);
                    if(m->variadic){ tv_append(&va_exp,&va,NULL); expand_tokvec(&va_exp,line,file); }
                    Dis *base=dis_add(dis_inter(node->dis, close->dis), m->name);
                    TokVec rep; tv_init(&rep);
                    expand_macro_body(&rep,m,raw,exp,&va,&va_exp,base,line,file);
                    TokNode *after=close->next;
                    TokNode *chain=NULL, **rt=&chain;
                    for(k=0;k<rep.n;k++){
                        if(rep.a[k].text[0]==0) continue;
                        TokNode *nn=tn_make(rep.a[k].text,rep.a[k].dis);
                        *rt=nn; rt=&nn->next;
                    }
                    *rt=after;
                    TokNode *q=node;
                    while(q!=after){ TokNode *nx=q->next; free(q->text); free(q); q=nx; }
                    *link=chain;
                    free(rep.a);
                    for(k=0;k<64;k++){ tv_free_tokens(&raw[k]); tv_free_tokens(&exp[k]); }
                    tv_free_tokens(&va); tv_free_tokens(&va_exp);
                    continue;
                }
            }
        }
        link=&node->next;
    }
}

static void expand_tokvec(TokVec *v, int line, const char *file){
    TokNode *head=NULL, **tp=&head; int k;
    for(k=0;k<v->n;k++){
        TokNode *nn=tn_make(v->a[k].text,v->a[k].dis);
        *tp=nn; tp=&nn->next;
    }
    tv_free_tokens(v);
    expand_nodes(&head,line,file);
    tv_init(v);
    TokNode *n; for(n=head;n;n=n->next){ Tok t; t.text=xstrdup(n->text); t.dis=n->dis; tv_push(v,t); }
    tn_free_list(head);
}

static const char *builtin_header(const char *name);
static int resolve_include_path(const char *inc, const char *curfile, char *out, int cap);

static void expand_macro_body(TokVec *out, Macro *m, TokVec *raw, TokVec *expanded,
                              TokVec *va_raw, TokVec *va_exp, Dis *base, int line, const char *file){
    TokVec body=tokenize_pp(m->body,NULL);
    TokVec sub; tv_init(&sub);
    int j;
    for(j=0;j<body.n;j++){
        Tok *bt=&body.a[j];
        if(!strcmp(bt->text,"#") && j+1<body.n){
            Tok *nx=&body.a[j+1];
            int pi=-1;
            if(m->variadic && (!strcmp(nx->text,"__VA_ARGS__") ||
               (m->variadic_name && !strcmp(nx->text,m->variadic_name)))){ pi=m->nparams; }
            else pi=find_param(m,nx->text);
            if(pi>=0){
                TokVec *src=NULL;
                if(pi==m->nparams && m->variadic) src=va_raw; else if(pi<32) src=&raw[pi];
                if(src){
                    char *str=stringify_tokens(src);
                    tv_push(&sub,tok_text(str,bt->dis)); free(str); j++; continue;
                }
            }
        }
        if(m->variadic && (!strcmp(bt->text,"__VA_ARGS__") ||
           (m->variadic_name && !strcmp(bt->text,m->variadic_name)))){
            TokVec *src=va_exp;
            int ispaste=(j>0 && !strcmp(body.a[j-1].text,"##")) || (j+1<body.n && !strcmp(body.a[j+1].text,"##"));
            if(ispaste) src=va_raw;
            if(src->n==0 && ispaste) tv_push(&sub,tok_text("",bt->dis));
            else tv_append(&sub,src,NULL);
            continue;
        }
        int pi=find_param(m,bt->text);
        if(pi>=0){
            TokVec *src;
            int ispaste=(j>0 && !strcmp(body.a[j-1].text,"##")) || (j+1<body.n && !strcmp(body.a[j+1].text,"##"));
            src=ispaste ? &raw[pi] : &expanded[pi];
            if(src->n==0 && ispaste) tv_push(&sub,tok_text("",bt->dis));
            else tv_append(&sub,src,NULL);
            continue;
        }
        tv_push(&sub,tok_text(bt->text,bt->dis));
    }
    TokVec res; tv_init(&res);
    for(j=0;j<sub.n;j++){
        if(!strcmp(sub.a[j].text,"##")){
            if(res.n>0 && j+1<sub.n){
                Tok left=res.a[--res.n];
                Tok right=sub.a[++j];
                PBuf cb; pb_init(&cb); pb_s(&cb,left.text); pb_s(&cb,right.text);
                free(left.text);
                Tok comb; comb.text=pb_take(&cb); comb.dis=left.dis;
                tv_push(&res,comb);
            } else if(j+1<sub.n){
                Tok right=sub.a[++j]; tv_push(&res,tok_text(right.text,right.dis));
            }
            continue;
        }
        tv_push(&res,tok_text(sub.a[j].text,sub.a[j].dis));
    }
    for(j=0;j<res.n;j++){
        if(res.a[j].text[0]==0) continue;
        res.a[j].dis=dis_union(res.a[j].dis,base);
        tv_push(out,res.a[j]);
    }
    free(res.a);
    tv_free_tokens(&body); tv_free_tokens(&sub);
}

static void expand_to_buf(const char *in, PBuf *out, Dis *dis, int line, const char *file){
    TokVec v=tokenize_pp(in,dis);
    TokNode *head=NULL, **tp=&head; int k;
    for(k=0;k<v.n;k++){
        TokNode *nn=tn_make(v.a[k].text,v.a[k].dis);
        *tp=nn; tp=&nn->next;
    }
    tv_free_tokens(&v);
    expand_nodes(&head,line,file);
    int first=1;
    TokNode *n; for(n=head;n;n=n->next){
        if(!n->text[0]) continue;
        if(!first) pb_ch(out,' ');
        pb_s(out,n->text); first=0;
    }
    tn_free_list(head);
}

static char *concat_strings(const char *s);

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
static char *prepare_if_expr(const char *expr,int line,const char *file,const char *curfile){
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
                int val=macro_find(nm)!=NULL || !strcmp(nm,"__LINE__") || !strcmp(nm,"__FILE__") || !strcmp(nm,"__COUNTER__") || !strcmp(nm,"__has_include") || !strcmp(nm,"__has_include_next");
                free(nm);
                if(paren){ while(k<n&&(expr[k]==' '||expr[k]=='\t'))k++; if(k<n&&expr[k]==')')k++; }
                pb_ch(&pre,val?'1':'0'); i=k; free(id); continue;
            }
            if(!strcmp(id,"__has_include") || !strcmp(id,"__has_include_next")){
                int k=j; while(k<n && (expr[k]==' '||expr[k]=='\t')) k++;
                if(k<n && expr[k]=='('){
                    int depth=1; k++; int start=k;
                    while(k<n && depth>0){
                        if(expr[k]=='(') depth++;
                        else if(expr[k]==')'){ depth--; if(depth==0) break; }
                        k++;
                    }
                    char *arg=xstrndup(expr+start,k-start);
                    char *a=arg; while(*a==' '||*a=='\t') a++;
                    int al=strlen(a); while(al>0 && (a[al-1]==' '||a[al-1]=='\t')) a[--al]=0;
                    char *name=NULL;
                    if(*a=='<'){
                        char *e=strchr(a+1,'>'); if(e) name=xstrndup(a+1,e-(a+1));
                    } else if(*a=='"'){
                        char *e=strchr(a+1,'"'); if(e) name=xstrndup(a+1,e-(a+1));
                    } else if(*a){
                        PBuf ex; pb_init(&ex); expand_to_buf(a,&ex,NULL,line,file);
                        char *x=ex.s; while(*x==' '||*x=='\t') x++;
                        if(*x=='<'){ char *e=strchr(x+1,'>'); if(e) name=xstrndup(x+1,e-(x+1)); }
                        else if(*x=='"'){ char *e=strchr(x+1,'"'); if(e) name=xstrndup(x+1,e-(x+1)); }
                        free(ex.s);
                    }
                    int ok=0;
                    if(name){ char path[1024]; ok=resolve_include_path(name,curfile,path,sizeof(path))!=0; free(name); }
                    pb_ch(&pre,ok?'1':'0');
                    if(k<n && expr[k]==')') k++;
                    i=k; free(arg); free(id); continue;
                }
            }
            pb_n(&pre,id,j-i); i=j; free(id); continue;
        }
        pb_ch(&pre,expr[i]); i++;
    }
    PBuf ex; pb_init(&ex); expand_to_buf(pre.s,&ex,NULL,line,file);
    char *res=pb_take(&ex); free(pre.s); return res;
}
static long long eval_if(const char *expr,int line,const char *file,const char *curfile){
    char *e=prepare_if_expr(expr,line,file,curfile);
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
                char *vn=trim_dup(par,strlen(par));
                if(*vn) m->variadic_name=vn; else free(vn);
                free(par);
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

static int resolve_include_path(const char *inc, const char *curfile, char *out, int cap){
    out[0]=0;
    if(builtin_header(inc)) return 2;
    if(curfile && inc[0]!='<'){
        char raw[1024]; const char *slash=strrchr(curfile,'/'); const char *bs=strrchr(curfile,'\\');
        const char *sep=slash>bs?slash:bs;
        if(sep){ int dl=sep-curfile+1; if(dl+(int)strlen(inc)+1<(int)sizeof(raw)){ memcpy(raw,curfile,dl); strcpy(raw+dl,inc); } else raw[0]=0; }
        else strcpy(raw,inc);
        normalize_path(raw,out,cap);
        FILE *f=fopen(out,"rb");
        if(f){ fclose(f); return 1; }
    }
    return 0;
}

static int find_and_process_include(const char *inc, const char *curfile, FILE *out, int depth){
    char path[1024];
    int kind=resolve_include_path(inc,curfile,path,sizeof(path));
    if(kind==2){ process_text(builtin_header(inc),out,inc,depth+1); return 1; }
    if(kind==1){
        if(once_has(path)) return 1;
        process_file(path,out,depth+1,path); return 1;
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
            char dirbuf[32]; int dlen=0;
            while(dn<q && dlen<(int)sizeof(dirbuf)-1) dirbuf[dlen++]=*dn++;
            dirbuf[dlen]=0;
            char *dir=dirbuf;
            char *rest=q; while(*rest==' '||*rest=='\t') rest++;
            /* trim trailing */
            int rl=strlen(rest); while(rl>0 && (rest[rl-1]=='\r'||rest[rl-1]==' '||rest[rl-1]=='\t')) rest[--rl]=0;
            if(!strcmp(dir,"if") || !strcmp(dir,"ifdef") || !strcmp(dir,"ifndef")){
                int parent=active, cond=0;
                if(parent){
                    if(!strcmp(dir,"if")) cond=eval_if(rest,logical_line,display,display);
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
                    int v=eval_if(rest,logical_line,display,display);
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
                        char *e=strchr(s,close);
                        if(e){
                            PBuf ib; pb_init(&ib); char *r;
                            for(r=s;r<e;r++) if(*r!=' ' && *r!='\t') pb_ch(&ib,*r);
                            inc=pb_take(&ib);
                        }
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
                    if(!strncmp(pr,"once",4) && !is_idc(pr[4])){
                        once_add(display);
                    } else if(!strncmp(pr,"push_macro",10) || !strncmp(pr,"pop_macro",9)){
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
    pp_counter=0;
    define_macro("__LP64__ 1", 1, "<builtin>");
    define_macro("__x86_64__ 1", 1, "<builtin>");
    define_macro("__linux__ 1", 1, "<builtin>");
    define_macro("__STDC__ 1", 1, "<builtin>");
    define_macro("__STDC_VERSION__ 199901L", 1, "<builtin>");
    define_macro("__SIZE_TYPE__ long", 1, "<builtin>");
    define_macro("__PTRDIFF_TYPE__ long", 1, "<builtin>");
    define_macro("__WCHAR_TYPE__ int", 1, "<builtin>");
    define_macro("__INT_MAX__ 2147483647", 1, "<builtin>");
    define_macro("__LONG_MAX__ 9223372036854775807L", 1, "<builtin>");
    define_macro("__LONG_LONG_MAX__ 9223372036854775807LL", 1, "<builtin>");
    define_macro("__SCHAR_MAX__ 127", 1, "<builtin>");
    define_macro("__SHRT_MAX__ 32767", 1, "<builtin>");
    define_macro("_Bool int", 1, "<builtin>");
    define_macro("__builtin_expect(x,y) (x)", 1, "<builtin>");
    define_macro("__builtin_constant_p(x) 0", 1, "<builtin>");
    define_macro("__attribute__(x)", 1, "<builtin>");
    define_macro("__attribute(x)", 1, "<builtin>");
    define_macro("__extension__", 1, "<builtin>");
    define_macro("__has_include(x) 0", 1, "<builtin>");
    define_macro("__has_include_next(x) 0", 1, "<builtin>");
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
