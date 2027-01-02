/* Minimal C preprocessor for SCC: includes, macros, conditionals, line/file. */
#include "scc.h"
static int scc_pp_pack_stack[32];
static int scc_pp_pack_sp = 0;
static int scc_pp_pack_val = 0;
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
static char *pp_base_file;
static int pp_time_ready;
static char pp_date_buf[16];
static char pp_time_buf[16];
static char pp_timestamp_buf[32];

static void pp_init_time_macros(void){
    static const char *mons[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    static const char *days[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
    time_t now;
    struct tm *tm;
    if(pp_time_ready) return;
    pp_time_ready=1;
    now=time(NULL);
    tm=localtime(&now);
    if(!tm){ strcpy(pp_date_buf,"Jan  1 1970"); strcpy(pp_time_buf,"00:00:00"); strcpy(pp_timestamp_buf,"Thu Jan  1 00:00:00 1970"); return; }
    sprintf(pp_date_buf,"%s %2d %04d", mons[tm->tm_mon>0&&tm->tm_mon<12?tm->tm_mon:0], tm->tm_mday, tm->tm_year+1900);
    sprintf(pp_time_buf,"%02d:%02d:%02d", tm->tm_hour, tm->tm_min, tm->tm_sec);
    sprintf(pp_timestamp_buf,"%s %s %02d %02d:%02d:%02d %04d",
            days[tm->tm_wday>=0&&tm->tm_wday<7?tm->tm_wday:0], mons[tm->tm_mon>0&&tm->tm_mon<12?tm->tm_mon:0],
            tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, tm->tm_year+1900);
}
static int is_dynamic_predefined(const char *name){
    return !strcmp(name,"__LINE__") || !strcmp(name,"__FILE__") || !strcmp(name,"__COUNTER__")
        || !strcmp(name,"__DATE__") || !strcmp(name,"__TIME__") || !strcmp(name,"__TIMESTAMP__")
        || !strcmp(name,"__BASE_FILE__");
}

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
static int is_id0(char c){ unsigned char u=(unsigned char)c; return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||c=='$'||u>=0x80; }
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

typedef struct Tok { char *text; Dis *dis; int ws; } Tok;
typedef struct TokVec { Tok *a; int n, cap; } TokVec;
static void tv_init(TokVec *v){ v->a=NULL; v->n=v->cap=0; }
static void tv_push(TokVec *v,Tok t){
    if(v->n>=v->cap){ v->cap=v->cap?v->cap*2:16; v->a=realloc(v->a,sizeof(Tok)*v->cap); }
    v->a[v->n++]=t;
}
static Tok tok_make(const char *s,const char *e,Dis *dis){ Tok t; t.text=xstrndup(s,(int)(e-s)); t.dis=dis; t.ws=0; return t; }
static Tok tok_text(const char *s,Dis *dis){ Tok t; t.text=xstrdup(s); t.dis=dis; t.ws=0; return t; }
static void tv_append(TokVec *v,const TokVec *src,Dis *dis){
    int k; for(k=0;k<src->n;k++){ Tok t; t.text=xstrdup(src->a[k].text); t.dis=dis?dis:src->a[k].dis; t.ws=src->a[k].ws; tv_push(v,t); }
}
static void tv_free_tokens(TokVec *v){ int k; for(k=0;k<v->n;k++) free(v->a[k].text); free(v->a); v->a=NULL; v->n=v->cap=0; }
static int is_quote_start(char c){ return c=='"'||c=='\''; }
static const char *puncts3[]={"...","<<=",">>=",NULL};
static const char *puncts2[]={"##","<<",">>","<=",">=","==","!=","&&","||","++","--","->","+=","-=","*=","/=","%=","&=","|=","^=",NULL};

/* Tokenize a preprocessor line into preprocessing tokens. */
static TokVec tokenize_pp(const char *s,Dis *dis){
    TokVec v; tv_init(&v); int i=0, ws=0;
    while(s[i]){
        char c=s[i];
        if(c==' '||c=='\t'||c=='\r'||c=='\n'){ ws=1; i++; continue; }
        int st=i;
        if(is_id0(c)){
            i++; while(is_idc(s[i])) i++;
            int len=i-st;
            int ispref=(len==1 && (s[st]=='L'||s[st]=='u'||s[st]=='U')) || (len==2 && s[st]=='u' && s[st+1]=='8');
            if(ispref && is_quote_start(s[i])){
                char q=s[i++];
                while(s[i]){ if(s[i]=='\\' && s[i+1]){ i+=2; continue; } if(s[i]==q){ i++; break; } i++; }
            }
            Tok t=tok_make(s+st,s+i,dis); t.ws=ws; ws=0; tv_push(&v,t); continue;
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
            Tok t=tok_make(s+st,s+i,dis); t.ws=ws; ws=0; tv_push(&v,t); continue;
        }
        if(is_quote_start(c)){
            char q=c; i++;
            while(s[i]){ if(s[i]=='\\' && s[i+1]){ i+=2; continue; } if(s[i]==q){ i++; break; } i++; }
            Tok t=tok_make(s+st,s+i,dis); t.ws=ws; ws=0; tv_push(&v,t); continue;
        }
        int matched=0, k;
        for(k=0;puncts3[k];k++){ if(!strncmp(s+i,puncts3[k],3)){ i+=3; Tok t=tok_make(s+st,s+i,dis); t.ws=ws; ws=0; tv_push(&v,t); matched=1; break; } }
        if(matched) continue;
        for(k=0;puncts2[k];k++){ if(!strncmp(s+i,puncts2[k],2)){ i+=2; Tok t=tok_make(s+st,s+i,dis); t.ws=ws; ws=0; tv_push(&v,t); matched=1; break; } }
        if(matched) continue;
        i++;
        Tok t=tok_make(s+st,s+i,dis); t.ws=ws; ws=0; tv_push(&v,t);
    }
    return v;
}

static char *stringify_tokens(const TokVec *arg){
    PBuf b; pb_init(&b); pb_ch(&b,'"');
    int k; for(k=0;k<arg->n;k++){
        if(k && arg->a[k].ws) pb_ch(&b,' ');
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

typedef struct TokNode { char *text; Dis *dis; int ws; struct TokNode *next; } TokNode;
static TokNode *tn_make_w(const char *text, Dis *dis, int ws){
    TokNode *n=malloc(sizeof(TokNode)); n->text=xstrdup(text?text:""); n->dis=dis; n->ws=ws; n->next=NULL; return n;
}
static TokNode *tn_make(const char *text, Dis *dis){ return tn_make_w(text,dis,0); }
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
            if(!strcmp(txt,"__DATE__") || !strcmp(txt,"__TIME__") || !strcmp(txt,"__TIMESTAMP__") || !strcmp(txt,"__BASE_FILE__")){
                const char *val;
                pp_init_time_macros();
                if(!strcmp(txt,"__DATE__")) val=pp_date_buf;
                else if(!strcmp(txt,"__TIME__")) val=pp_time_buf;
                else if(!strcmp(txt,"__TIMESTAMP__")) val=pp_timestamp_buf;
                else val=(file&&!strcmp(file,"<builtin>"))?(pp_base_file?pp_base_file:""):(pp_base_file?pp_base_file:(file?file:""));
                PBuf qb; pb_init(&qb); pb_ch(&qb,'"'); pb_s(&qb,val); pb_ch(&qb,'"');
                free(node->text); node->text=pb_take(&qb); link=&node->next; continue;
            }
            Macro *m=macro_find(txt);
            if(m && !dis_has(node->dis,txt)){
                if(!m->is_func){
                    Dis *base=dis_add(node->dis,m->name);
                    TokVec bt=tokenize_pp(m->body,base);
                    TokNode *rep=NULL, **rt=&rep; int k; int orig_ws=node->ws;
                    for(k=0;k<bt.n;k++){ TokNode *nn=tn_make_w(bt.a[k].text,base,k==0?orig_ws:bt.a[k].ws); *rt=nn; rt=&nn->next; }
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
                        if(!strcmp(ct,"(")){ depth++; { Tok at=tok_text(ct,p->dis); at.ws=p->ws; tv_push(&cur,at); } p=p->next; continue; }
                        if(!strcmp(ct,")")){
                            depth--;
                            if(depth==0){ close=p; break; }
                            { Tok at=tok_text(ct,p->dis); at.ws=p->ws; tv_push(&cur,at); } p=p->next; continue;
                        }
                        if(!strcmp(ct,",") && depth==1){
                            if(nargs<64){ raw[nargs++]=cur; tv_init(&cur); }
                            p=p->next; continue;
                        }
                        { Tok at=tok_text(ct,p->dis); at.ws=p->ws; tv_push(&cur,at); } p=p->next;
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
                    TokNode *chain=NULL, **rt=&chain; int first_rep=1;
                    for(k=0;k<rep.n;k++){
                        if(rep.a[k].text[0]==0) continue;
                        TokNode *nn=tn_make_w(rep.a[k].text,rep.a[k].dis,first_rep?node->ws:rep.a[k].ws);
                        first_rep=0; *rt=nn; rt=&nn->next;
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
        TokNode *nn=tn_make_w(v->a[k].text,v->a[k].dis,v->a[k].ws);
        *tp=nn; tp=&nn->next;
    }
    tv_free_tokens(v);
    expand_nodes(&head,line,file);
    tv_init(v);
    TokNode *n; for(n=head;n;n=n->next){ Tok t; t.text=xstrdup(n->text); t.dis=n->dis; t.ws=n->ws; tv_push(v,t); }
    tn_free_list(head);
}

static const char *builtin_header(const char *name);
static int resolve_include_path(const char *inc, const char *curfile, char *out, int cap);

static void expand_macro_body(TokVec *out, Macro *m, TokVec *raw, TokVec *expanded,
                              TokVec *va_raw, TokVec *va_exp, Dis *base, int line, const char *file){
    TokVec orig=tokenize_pp(m->body,NULL);
    TokVec body; tv_init(&body);
    int j;
    for(j=0;j<orig.n;j++){
        if(!strcmp(orig.a[j].text,"__VA_OPT__") && j+1<orig.n && !strcmp(orig.a[j+1].text,"(")){
            int depth=1, k=j+2, start=k;
            while(k<orig.n && depth>0){
                if(!strcmp(orig.a[k].text,"(")) depth++;
                else if(!strcmp(orig.a[k].text,")")) depth--;
                if(depth>0) k++;
            }
            int close=k<orig.n?k:orig.n;
            if(m->variadic && va_raw && va_raw->n>0){
                int t; for(t=start;t<close;t++) tv_push(&body,orig.a[t]);
            }
            j=close;
            continue;
        }
        tv_push(&body,orig.a[j]);
    }
    free(orig.a);
    TokVec sub; tv_init(&sub);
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
                    { Tok st=tok_text(str,bt->dis); st.ws=bt->ws; tv_push(&sub,st); } free(str); j++; continue;
                }
            }
        }
        if(m->variadic && (!strcmp(bt->text,"__VA_ARGS__") ||
           (m->variadic_name && !strcmp(bt->text,m->variadic_name)))){
            TokVec *src=va_exp;
            int ispaste=(j>0 && !strcmp(body.a[j-1].text,"##")) || (j+1<body.n && !strcmp(body.a[j+1].text,"##"));
            if(ispaste) src=va_raw;
            if(src->n==0 && ispaste){ Tok st=tok_text("\x01",bt->dis); st.ws=bt->ws; tv_push(&sub,st); }
            else { int before=sub.n; tv_append(&sub,src,NULL); if(sub.n>before) sub.a[before].ws=bt->ws; }
            continue;
        }
        int pi=find_param(m,bt->text);
        if(pi>=0){
            TokVec *src;
            int ispaste=(j>0 && !strcmp(body.a[j-1].text,"##")) || (j+1<body.n && !strcmp(body.a[j+1].text,"##"));
            src=ispaste ? &raw[pi] : &expanded[pi];
            if(src->n==0 && ispaste){ Tok st=tok_text("",bt->dis); st.ws=bt->ws; tv_push(&sub,st); }
            else { int before=sub.n; tv_append(&sub,src,NULL); if(sub.n>before) sub.a[before].ws=bt->ws; }
            continue;
        }
        { Tok st=tok_text(bt->text,bt->dis); st.ws=bt->ws; tv_push(&sub,st); }
    }
    TokVec res; tv_init(&res);
    for(j=0;j<sub.n;j++){
        if(!strcmp(sub.a[j].text,"##")){
            if(res.n>0 && j+1<sub.n){
                Tok left=res.a[--res.n];
                Tok right=sub.a[++j];
                if(!strcmp(right.text,"\x01")){
                    /* GNU extension: , ## __VA_ARGS__ drops the comma when args are empty. */
                    if(!strcmp(left.text,",")) free(left.text);
                    else tv_push(&res,left);
                } else {
                    PBuf cb; pb_init(&cb); pb_s(&cb,left.text); pb_s(&cb,right.text);
                    free(left.text);
                    Tok comb; comb.text=pb_take(&cb); comb.dis=left.dis; comb.ws=left.ws;
                    tv_push(&res,comb);
                }
            } else if(j+1<sub.n){
                { Tok right=sub.a[++j]; Tok rtok=tok_text(right.text,right.dis); rtok.ws=right.ws; tv_push(&res,rtok); }
            }
            continue;
        }
        { Tok rtok=tok_text(sub.a[j].text,sub.a[j].dis); rtok.ws=sub.a[j].ws; tv_push(&res,rtok); }
    }
    for(j=0;j<res.n;j++){
        if(res.a[j].text[0]==0 || res.a[j].text[0]==1) continue;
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
        TokNode *nn=tn_make_w(v.a[k].text,v.a[k].dis,v.a[k].ws);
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
typedef struct PVal { unsigned long long v; int u; } PVal;
static PVal pv_make(unsigned long long v,int u){ PVal r; r.v=v; r.u=u; return r; }
static PVal pv_signed(long long v){ return pv_make((unsigned long long)v,0); }
static int pv_true(PVal a){ return a.v!=0; }
static PVal pe_cond(PExpr *e);
static int pe_hexval(int c){
    if(c>='0'&&c<='9') return c-'0';
    if(c>='a'&&c<='f') return c-'a'+10;
    if(c>='A'&&c<='F') return c-'A'+10;
    return -1;
}
/* Parse one escape sequence after backslash; advances e->pos. */
static int pe_char_escape(PExpr *e){
    char t=e->s[e->pos++];
    if(t>='0'&&t<='7'){
        int v=t-'0', n=1;
        while(n<3 && e->s[e->pos]>='0' && e->s[e->pos]<='7'){ v=v*8+(e->s[e->pos++]-'0'); n++; }
        return v;
    }
    if(t=='x'){
        int v=0, n=0, d;
        while((d=pe_hexval(e->s[e->pos]))>=0){ v=v*16+d; e->pos++; n++; }
        return n?v:0;
    }
    if(t=='u' || t=='U'){
        int cnt=t=='u'?4:8, v=0, i, d;
        for(i=0;i<cnt;i++){
            d=pe_hexval(e->s[e->pos]);
            if(d<0) return v;
            v=v*16+d; e->pos++;
        }
        return v;
    }
    switch(t){
        case 'a': return '\a'; case 'b': return '\b'; case 'f': return '\f';
        case 'n': return '\n'; case 'r': return '\r'; case 't': return '\t';
        case 'v': return '\v'; case '\\': return '\\'; case '\'': return '\'';
        case '"': return '"'; case '?': return '?';
        default: return (unsigned char)t;
    }
}
static long long pe_char_const(PExpr *e){
    long long v=0; int n=0;
    if(e->s[e->pos]=='\'') { e->pos++; }
    else {
        /* optional wide/UTF prefix */
        if(e->s[e->pos]=='L' || e->s[e->pos]=='u' || e->s[e->pos]=='U') e->pos++;
        if(e->s[e->pos]=='\'') e->pos++;
    }
    while(e->s[e->pos] && e->s[e->pos]!='\''){
        int ch;
        if(e->s[e->pos]=='\\'){ e->pos++; ch=pe_char_escape(e); }
        else ch=(unsigned char)e->s[e->pos++];
        if(n==0) v=ch; else v=(v<<8)|(ch&0xff);
        n++;
    }
    if(e->s[e->pos]=='\'') e->pos++;
    return v;
}
static PVal pe_unary(PExpr *e){
    pe_skip(e); char c=e->s[e->pos];
    if(c=='+'){e->pos++;return pe_unary(e);}
    if(c=='-'){
        e->pos++; PVal a=pe_unary(e);
        if(a.u) a.v=0ULL-a.v;
        else a.v=(unsigned long long)(-(long long)a.v);
        return a;
    }
    if(c=='!'){e->pos++; return pv_signed(!pv_true(pe_unary(e)));}
    if(c=='~'){ e->pos++; PVal a=pe_unary(e); a.v=~a.v; return a; }
    if(c=='('){ e->pos++; PVal v=pe_cond(e); pe_match(e,")"); return v; }
    if(c=='\'') return pv_signed(pe_char_const(e));
    if((c=='L' || c=='u' || c=='U') && e->s[e->pos+1]=='\'') return pv_signed(pe_char_const(e));
    if(c>='0'&&c<='9'){
        const char *q=e->s+e->pos; int base=10; unsigned long long v=0; int has_u=0;
        if(q[0]=='0' && (q[1]=='x'||q[1]=='X')){ base=16; q+=2; }
        else if(q[0]=='0' && (q[1]=='b'||q[1]=='B')){ base=2; q+=2; }
        else if(q[0]=='0'){ base=8; q+=1; }
        for(;;){
            int d;
            if(*q>='0'&&*q<='9') d=*q-'0';
            else if(*q>='a'&&*q<='f') d=*q-'a'+10;
            else if(*q>='A'&&*q<='F') d=*q-'A'+10;
            else break;
            if(d>=base) break;
            v=v*(unsigned long long)base+(unsigned long long)d; q++;
        }
        while(*q=='u'||*q=='U'||*q=='l'||*q=='L'){
            if(*q=='u'||*q=='U') has_u=1;
            q++;
        }
        e->pos=q-e->s;
        /* Preprocessor arithmetic uses intmax_t/uintmax_t; values above
           INTMAX_MAX become unsigned even without a u/U suffix. */
        return pv_make(v, has_u || v > 9223372036854775807ULL);
    }
    if(is_id0(c)){
        int st=e->pos; while(is_idc(e->s[e->pos])) e->pos++;
        (void)st; return pv_signed(0); /* undefined identifiers are 0 */
    }
    e->err=1; return pv_signed(0);
}
static PVal pe_mul(PExpr *e){
    PVal v=pe_unary(e);
    for(;;){
        if(pe_match(e,"*")){
            PVal r=pe_unary(e); int u=v.u||r.u; v=pv_make(v.v*r.v,u);
        } else if(pe_match(e,"/")){
            PVal r=pe_unary(e); int u=v.u||r.u;
            if(r.v==0){ e->err=1; v=pv_make(0,u); }
            else if(u){ v=pv_make(v.v/r.v,1); }
            else {
                long long a=(long long)v.v, b=(long long)r.v;
                if(a==(-9223372036854775807LL-1) && b==-1) v=pv_make((unsigned long long)a,0);
                else v=pv_signed(a/b);
            }
        } else if(pe_match(e,"%")){
            PVal r=pe_unary(e); int u=v.u||r.u;
            if(r.v==0){ e->err=1; v=pv_make(0,u); }
            else if(u){ v=pv_make(v.v%r.v,1); }
            else {
                long long a=(long long)v.v, b=(long long)r.v;
                if(a==(-9223372036854775807LL-1) && b==-1) v=pv_signed(0);
                else v=pv_signed(a%b);
            }
        } else break;
    }
    return v;
}
static PVal pe_add(PExpr *e){
    PVal v=pe_mul(e);
    for(;;){
        if(pe_match(e,"+")){ PVal r=pe_mul(e); v=pv_make(v.v+r.v,v.u||r.u); }
        else if(pe_match(e,"-")){ PVal r=pe_mul(e); v=pv_make(v.v-r.v,v.u||r.u); }
        else break;
    }
    return v;
}
static PVal pe_shift(PExpr *e){
    PVal v=pe_add(e);
    for(;;){
        if(pe_match(e,"<<")){
            PVal r=pe_add(e); int cnt=(int)r.v;
            if(r.v>=64){ e->err=1; v.v=0; }
            else v.v = v.v << cnt;
        } else if(pe_match(e,">>")){
            PVal r=pe_add(e); int cnt=(int)r.v;
            if(r.v>=64){ e->err=1; v.v=0; }
            else if(v.u) v.v = v.v >> cnt;
            else v.v=(unsigned long long)((long long)v.v >> cnt);
        } else break;
    }
    return v;
}
static PVal pe_rel(PExpr *e){
    PVal v=pe_shift(e);
    for(;;){
        int op=0;
        if(pe_match(e,"<=")) op=1;
        else if(pe_match(e,">=")) op=2;
        else if(pe_match(e,"<")) op=3;
        else if(pe_match(e,">")) op=4;
        else break;
        PVal r=pe_shift(e); int u=v.u||r.u, res;
        if(u){
            unsigned long long a=v.v,b=r.v;
            res = op==1 ? a<=b : op==2 ? a>=b : op==3 ? a<b : a>b;
        } else {
            long long a=(long long)v.v,b=(long long)r.v;
            res = op==1 ? a<=b : op==2 ? a>=b : op==3 ? a<b : a>b;
        }
        v=pv_signed(res);
    }
    return v;
}
static PVal pe_eq(PExpr *e){
    PVal v=pe_rel(e);
    for(;;){
        int op=0;
        if(pe_match(e,"==")) op=1;
        else if(pe_match(e,"!=")) op=2;
        else break;
        PVal r=pe_rel(e); int res=(v.v==r.v);
        v=pv_signed(op==1?res:!res);
    }
    return v;
}
static PVal pe_band(PExpr *e){
    PVal v=pe_eq(e);
    for(;;){
        pe_skip(e);
        if(e->s[e->pos]=='&' && e->s[e->pos+1]!='&'){
            e->pos++; PVal r=pe_eq(e); v=pv_make(v.v&r.v,v.u||r.u);
        } else break;
    }
    return v;
}
static PVal pe_bxor(PExpr *e){
    PVal v=pe_band(e);
    while(pe_match(e,"^")){ PVal r=pe_band(e); v=pv_make(v.v^r.v,v.u||r.u); }
    return v;
}
static PVal pe_bor(PExpr *e){
    PVal v=pe_bxor(e);
    for(;;){
        pe_skip(e);
        if(e->s[e->pos]=='|' && e->s[e->pos+1]!='|'){
            e->pos++; PVal r=pe_bxor(e); v=pv_make(v.v|r.v,v.u||r.u);
        } else break;
    }
    return v;
}
static PVal pe_land(PExpr *e){
    PVal v=pe_bor(e);
    for(;;){
        pe_skip(e);
        if(e->s[e->pos]=='&'&&e->s[e->pos+1]=='&'){
            e->pos+=2; pe_skip(e);
            if(!pv_true(v)){
                int old=e->err; PVal x=pe_bor(e); (void)x; e->err=old; v=pv_signed(0);
            } else {
                PVal r=pe_bor(e); v=pv_signed(pv_true(r));
            }
        } else break;
    }
    return v;
}
static PVal pe_lor(PExpr *e){
    PVal v=pe_land(e);
    for(;;){
        pe_skip(e);
        if(e->s[e->pos]=='|'&&e->s[e->pos+1]=='|'){
            e->pos+=2;
            if(pv_true(v)){
                int old=e->err; PVal x=pe_land(e); (void)x; e->err=old; v=pv_signed(1);
            } else {
                PVal r=pe_land(e); v=pv_signed(pv_true(r));
            }
        } else break;
    }
    return v;
}
static PVal pe_cond(PExpr *e){
    PVal c=pe_lor(e); pe_skip(e);
    if(e->s[e->pos]=='?'){
        e->pos++;
        if(pv_true(c)){
            PVal a=pe_cond(e); pe_match(e,":");
            int old=e->err; PVal b=pe_cond(e); e->err=old;
            return pv_make(a.v,a.u||b.u);
        } else {
            int old=e->err; PVal a=pe_cond(e); (void)a; e->err=old;
            pe_match(e,":");
            PVal b=pe_cond(e);
            return pv_make(b.v,a.u||b.u);
        }
    }
    return c;
}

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
                int val=macro_find(nm)!=NULL || is_dynamic_predefined(nm) || !strcmp(nm,"__has_include") || !strcmp(nm,"__has_include_next");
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
    PExpr pe={e,0,0}; PVal v=pe_cond(&pe);
    free(e); return pv_true(v) ? 1 : 0;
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
        "#define SEEK_SET 0\n#define SEEK_CUR 1\n#define SEEK_END 2\n"
        "typedef struct FILE FILE;\n"
        "int printf(const char *fmt, ...);\nint sprintf(char *s, const char *fmt, ...);\n"
        "int snprintf(char *s, int n, const char *fmt, ...);\nint sscanf(const char *s, const char *fmt, ...);\n"
        "int puts(const char *s);\nint putchar(int c);\nint getchar(void);\n"
        "FILE *fopen(const char *p, const char *m);\nint fclose(FILE *f);\n"
        "int fwrite(const void *p, int s, int n, FILE *f);\nint fread(void *p, int s, int n, FILE *f);\n"
        "int fprintf(FILE *f, const char *fmt, ...);\nint fgetc(FILE *f);\nint fputc(int c, FILE *f);\n"
        "int getc(FILE *f);\nint ungetc(int c, FILE *f);\nint fflush(FILE *f);\n"
        "char *fgets(char *s, int n, FILE *f);\nint feof(FILE *f);\nint ferror(FILE *f);\n"
        "void rewind(FILE *f);\nint fseek(FILE *f, long off, int whence);\n"
        "void perror(const char *s);\nint remove(const char *p);\nint rename(const char *a, const char *b);\n"
        "#if defined(__SCC_MACHO__)\n"
        "extern FILE *__stdinp;\nextern FILE *__stdoutp;\nextern FILE *__stderrp;\n"
        "#define stdin __stdinp\n#define stdout __stdoutp\n#define stderr __stderrp\n"
        "#else\n"
        "extern FILE *stdin;\nextern FILE *stdout;\nextern FILE *stderr;\n"
        "#endif\n";
    if(!strcmp(name,"stdlib.h")) return
        "#define NULL 0\n#define EXIT_SUCCESS 0\n#define EXIT_FAILURE 1\n"
        "#define RAND_MAX 2147483647\n"
        "int abs(int x);\nlong labs(long x);\nint atoi(const char *s);\nlong atol(const char *s);\n"
        "long strtol(const char *s, char **e, int b);\nunsigned long strtoul(const char *s, char **e, int b);\n"
        "double strtod(const char *s, char **e);\n"
        "void *malloc(int n);\nvoid *calloc(int n, int m);\nvoid *realloc(void *p, int n);\nvoid free(void *p);\n"
        "void exit(int c);\nvoid abort(void);\nint rand(void);\nvoid srand(unsigned int s);\n"
        "int system(const char *s);\n";
    if(!strcmp(name,"string.h")) return
        "int strlen(const char *s);\nint strcmp(const char *a, const char *b);\n"
        "char *strcpy(char *d, const char *s);\nvoid *memset(void *p, int c, int n);\n"
        "void *memcpy(void *d, const void *s, int n);\nvoid *memmove(void *d, const void *s, int n);\n"
        "int memcmp(const void *a, const void *b, int n);\nvoid *memchr(const void *p, int c, int n);\n"
        "char *strncpy(char *d, const char *s, int n);\nchar *strcat(char *d, const char *s);\n"
        "char *strncat(char *d, const char *s, int n);\nint strncmp(const char *a, const char *b, int n);\n"
        "char *strchr(const char *s, int c);\nchar *strrchr(const char *s, int c);\n"
        "char *strstr(const char *h, const char *n);\nchar *strdup(const char *s);\nchar *strerror(int e);\n";
    if(!strcmp(name,"stdint.h")) return
        "typedef signed char int8_t;\ntypedef short int16_t;\ntypedef int int32_t;\ntypedef long int64_t;\n"
        "typedef unsigned char uint8_t;\ntypedef unsigned short uint16_t;\ntypedef unsigned int uint32_t;\ntypedef unsigned long uint64_t;\n"
        "typedef signed char int_least8_t;\ntypedef short int_least16_t;\ntypedef int int_least32_t;\ntypedef long int_least64_t;\n"
        "typedef unsigned char uint_least8_t;\ntypedef unsigned short uint_least16_t;\ntypedef unsigned int uint_least32_t;\ntypedef unsigned long uint_least64_t;\n"
        "typedef long intptr_t;\ntypedef unsigned long uintptr_t;\ntypedef long intmax_t;\ntypedef unsigned long uintmax_t;\n"
        "typedef unsigned long size_t;\ntypedef long ptrdiff_t;\n"
        "#define INT8_MIN (-128)\n#define INT8_MAX 127\n#define UINT8_MAX 255\n"
        "#define INT16_MIN (-32767-1)\n#define INT16_MAX 32767\n#define UINT16_MAX 65535\n"
        "#define INT32_MIN (-2147483647-1)\n#define INT32_MAX 2147483647\n#define UINT32_MAX 4294967295U\n"
        "#define INT64_MIN (-9223372036854775807L-1)\n#define INT64_MAX 9223372036854775807L\n#define UINT64_MAX 18446744073709551615UL\n"
        "#define INTPTR_MAX 9223372036854775807L\n#define UINTPTR_MAX 18446744073709551615UL\n"
        "#define SIZE_MAX 18446744073709551615UL\n";
    if(!strcmp(name,"stddef.h")) return
        "#define NULL 0\n#define offsetof(t,m) __builtin_offsetof(t,m)\n"
        "typedef unsigned long size_t;\ntypedef long ptrdiff_t;\ntypedef int wchar_t;\n";
    if(!strcmp(name,"stdarg.h")) return
        "typedef char *va_list;\n"
        "#define va_start(ap,last) ((ap)=__builtin_va_start())\n"
        "#define va_arg(ap,t) __builtin_va_arg(ap,t)\n"
        "#define va_end(ap) ((void)0)\n#define va_copy(d,s) ((d)=(s))\n";
    if(!strcmp(name,"limits.h")) return
        "#define CHAR_BIT 8\n#define SCHAR_MIN (-128)\n#define SCHAR_MAX 127\n#define UCHAR_MAX 255\n"
        "#define CHAR_MIN (-128)\n#define CHAR_MAX 127\n#define SHRT_MIN (-32767-1)\n#define SHRT_MAX 32767\n#define USHRT_MAX 65535\n"
        "#define INT_MAX 2147483647\n#define INT_MIN (-2147483647-1)\n#define UINT_MAX 4294967295U\n"
        "#define LONG_MAX 9223372036854775807L\n#define LONG_MIN (-9223372036854775807L-1)\n#define ULONG_MAX 18446744073709551615UL\n"
        "#define LLONG_MAX 9223372036854775807LL\n#define LLONG_MIN (-9223372036854775807LL-1)\n#define ULLONG_MAX 18446744073709551615ULL\n";
    if(!strcmp(name,"stdbool.h")) return "#define bool _Bool\n#define true 1\n#define false 0\n#define __bool_true_false_are_defined 1\n";
    if(!strcmp(name,"stdalign.h")) return "#define alignas _Alignas\n#define alignof _Alignof\n#define __alignas_is_defined 1\n#define __alignof_is_defined 1\n";
    if(!strcmp(name,"stdnoreturn.h")) return "#define noreturn _Noreturn\n";
    if(!strcmp(name,"ctype.h")) return
        "int isdigit(int c);\nint isalpha(int c);\nint isalnum(int c);\nint isspace(int c);\n"
        "int islower(int c);\nint isupper(int c);\nint isprint(int c);\nint iscntrl(int c);\n"
        "int ispunct(int c);\nint isxdigit(int c);\nint tolower(int c);\nint toupper(int c);\n";
    if(!strcmp(name,"math.h")) return
        "#define M_PI 3.14159265358979323846\n#define M_E 2.7182818284590452354\n"
        "#define HUGE_VAL (1.7976931348623157e+308 * 2.0)\n"
        "int abs(int x);\ndouble fabs(double x);\ndouble sin(double x);\ndouble cos(double x);\n"
        "double tan(double x);\ndouble asin(double x);\ndouble acos(double x);\ndouble atan(double x);\n"
        "double atan2(double y, double x);\ndouble sqrt(double x);\ndouble pow(double x, double y);\n"
        "double exp(double x);\ndouble log(double x);\ndouble log10(double x);\ndouble floor(double x);\n"
        "double ceil(double x);\ndouble fmod(double x, double y);\n"
        "double sinh(double x);\ndouble cosh(double x);\ndouble tanh(double x);\n"
        "double round(double x);\ndouble trunc(double x);\ndouble rint(double x);\n"
        "double nearbyint(double x);\ndouble erf(double x);\ndouble erfc(double x);\n"
        "double lgamma(double x);\ndouble tgamma(double x);\ndouble log2(double x);\n"
        "double exp2(double x);\ndouble expm1(double x);\ndouble log1p(double x);\n"
        "double cbrt(double x);\ndouble hypot(double x, double y);\n"
        "double ldexp(double x, int e);\ndouble frexp(double x, int *e);\n"
        "double modf(double x, double *i);\ndouble copysign(double x, double y);\n"
        "double fma(double x, double y, double z);\ndouble fmax(double x, double y);\n"
        "double fmin(double x, double y);\ndouble fdim(double x, double y);\n"
        "double nextafter(double x, double y);\n"
        "long lround(double x);\nlong long llround(double x);\n"
        "float fabsf(float x);\nfloat sqrtf(float x);\nfloat sinf(float x);\nfloat cosf(float x);\n"
        "float tanf(float x);\nfloat expf(float x);\nfloat logf(float x);\nfloat powf(float x, float y);\n"
        "float floorf(float x);\nfloat ceilf(float x);\nfloat roundf(float x);\n"
        "int isnan(double x);\nint isinf(double x);\nint isfinite(double x);\n";
    if(!strcmp(name,"float.h")) return
        "#define FLT_RADIX 2\n#define FLT_MANT_DIG 24\n#define DBL_MANT_DIG 53\n#define DBL_DIG 15\n#define FLT_DIG 6\n"
        "#define FLT_MIN_EXP (-125)\n#define FLT_MAX_EXP 128\n#define DBL_MIN_EXP (-1021)\n#define DBL_MAX_EXP 1024\n"
        "#define FLT_EPSILON 1.19209290e-7F\n#define DBL_EPSILON 2.2204460492503131e-16\n"
        "#define FLT_MIN 1.17549435e-38F\n#define DBL_MIN 2.2250738585072014e-308\n"
        "#define FLT_MAX 3.40282347e+38F\n#define DBL_MAX 1.7976931348623157e+308\n";
    if(!strcmp(name,"wchar.h")) return
        "#define NULL 0\ntypedef int wchar_t;\ntypedef unsigned long size_t;\n";
    if(!strcmp(name,"assert.h")) return
        "#ifndef __SCC_ASSERT_H\n#define __SCC_ASSERT_H\n"
        "#ifdef NDEBUG\n#define assert(x) ((void)0)\n"
        "#else\nvoid abort(void);\n#define assert(x) ((x)?(void)0:abort())\n#endif\n"
        "#endif\n";
    if(!strcmp(name,"errno.h")) return
        "int *__errno_location(void);\n#define errno (*__errno_location())\n"
        "#define EPERM 1\n#define ENOENT 2\n#define ESRCH 3\n#define EINTR 4\n#define EIO 5\n#define EBADF 9\n"
        "#define EAGAIN 11\n#define ENOMEM 12\n#define EACCES 13\n#define EFAULT 14\n#define EBUSY 16\n#define EEXIST 17\n#define EINVAL 22\n";
    if(!strcmp(name,"setjmp.h")) return
        "typedef long jmp_buf[25];\ntypedef long sigjmp_buf[25];\n"
        "int setjmp(jmp_buf env);\nvoid longjmp(jmp_buf env, int val);\n"
        "int __sigsetjmp(sigjmp_buf env, int savemask);\n#define sigsetjmp(env,savemask) __sigsetjmp(env,savemask)\nvoid siglongjmp(sigjmp_buf env, int val);\n";
    if(!strcmp(name,"pthread.h")) return
        "#ifndef __SCC_PTHREAD_H\n#define __SCC_PTHREAD_H\n"
        "#define NULL 0\ntypedef unsigned long size_t;\n"
        "typedef unsigned long pthread_t;\ntypedef unsigned int pthread_key_t;\n"
        "typedef union { char __size[56]; long __al; } pthread_attr_t;\n"
        "typedef union { char __size[40]; long __al; } pthread_mutex_t;\n"
        "typedef union { char __size[48]; long __al; } pthread_cond_t;\n"
        "typedef union { char __size[4]; int __al; } pthread_condattr_t;\n"
        "typedef union { char __size[4]; int __al; } pthread_mutexattr_t;\n"
        "typedef union { char __size[8]; long __al; } pthread_rwlock_t;\n"
        "typedef union { char __size[56]; long __al; } pthread_rwlockattr_t;\n"
        "#define PTHREAD_PROCESS_SHARED 1\n#define PTHREAD_PROCESS_PRIVATE 0\n"
        "#define PTHREAD_MUTEX_INITIALIZER { { 0 } }\n#define PTHREAD_COND_INITIALIZER { { 0 } }\n"
        "int pthread_create(pthread_t *t, const void *a, void *(*fn)(void *), void *arg);\n"
        "int pthread_join(pthread_t t, void **r);\nvoid pthread_exit(void *r);\npthread_t pthread_self(void);\n"
        "int pthread_condattr_init(pthread_condattr_t *a);\nint pthread_condattr_destroy(pthread_condattr_t *a);\n"
        "int pthread_condattr_setpshared(pthread_condattr_t *a, int v);\n"
        "int pthread_cond_init(pthread_cond_t *c, const pthread_condattr_t *a);\n"
        "int pthread_cond_destroy(pthread_cond_t *c);\nint pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m);\n"
        "int pthread_cond_signal(pthread_cond_t *c);\nint pthread_cond_broadcast(pthread_cond_t *c);\n"
        "int pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *a);\n"
        "int pthread_mutex_destroy(pthread_mutex_t *m);\nint pthread_mutex_lock(pthread_mutex_t *m);\n"
        "int pthread_mutex_unlock(pthread_mutex_t *m);\n#endif\n";
    if(!strcmp(name,"sys/mman.h")) return
        "#define PROT_NONE 0\n#define PROT_READ 1\n#define PROT_WRITE 2\n#define PROT_EXEC 4\n"
        "#define MAP_SHARED 1\n#define MAP_PRIVATE 2\n#define MAP_FIXED 16\n#define MAP_ANONYMOUS 32\n#define MAP_FAILED ((void*)-1)\n"
        "void *mmap(void *addr, unsigned long len, int prot, int flags, int fd, long off);\n"
        "int munmap(void *addr, unsigned long len);\nint mprotect(void *addr, unsigned long len, int prot);\n";
    if(!strcmp(name,"sys/types.h")) return
        "typedef unsigned long size_t;\ntypedef long ssize_t;\ntypedef int pid_t;\ntypedef long time_t;\ntypedef long off_t;\n";
    if(!strcmp(name,"unistd.h")) return
        "#define STDIN_FILENO 0\n#define STDOUT_FILENO 1\n#define STDERR_FILENO 2\n"
        "typedef unsigned long size_t;\ntypedef long ssize_t;\ntypedef int pid_t;\n"
        "int fork(void);\nint getpid(void);\nint kill(int pid, int sig);\nunsigned int sleep(unsigned int s);\n"
        "int close(int fd);\nlong read(int fd, void *b, unsigned long n);\nlong write(int fd, const void *b, unsigned long n);\n"
        "void _exit(int c);\nchar *getcwd(char *b, unsigned long n);\n";
    if(!strcmp(name,"signal.h")) return
        "typedef int sig_atomic_t;\n"
        "typedef void (*sighandler_t)(int);\n#define SIGCHLD 17\n#define SIGUSR1 10\n#define SIGINT 2\n#define SIGTERM 15\n"
        "#if defined(__SCC_ELF__)\n"
        "typedef struct { unsigned long __val[16]; } sigset_t;\n"
        "struct sigaction { sighandler_t sa_handler; sigset_t sa_mask; int sa_flags; void (*sa_restorer)(void); };\n"
        "#else\n"
        "typedef unsigned long sigset_t;\n"
        "struct sigaction { sighandler_t sa_handler; sigset_t sa_mask; int sa_flags; };\n"
        "#endif\n"
        "#define SIG_BLOCK 0\n#define SIG_UNBLOCK 1\n#define SIG_SETMASK 2\n"
        "int sigemptyset(sigset_t *s);\nint sigaddset(sigset_t *s, int sig);\nint sigismember(const sigset_t *s, int sig);\n"
        "int sigaction(int sig, const struct sigaction *a, struct sigaction *o);\nint sigprocmask(int how, const sigset_t *s, sigset_t *o);\n"
        "int kill(int pid, int sig);\n";
    if(!strcmp(name,"semaphore.h")) return
        "typedef union { char __size[32]; long __al; } sem_t;\n"
        "int sem_init(sem_t *s, int pshared, unsigned int v);\nint sem_destroy(sem_t *s);\n"
        "int sem_wait(sem_t *s);\nint sem_post(sem_t *s);\n";
    if(!strcmp(name,"sys/wait.h")) return "typedef int pid_t;\npid_t wait(int *status);\n";
    if(!strcmp(name,"sys/time.h")) return
        "typedef long time_t;\ntypedef long suseconds_t;\nstruct timeval { time_t tv_sec; suseconds_t tv_usec; };\n"
        "int gettimeofday(struct timeval *tv, void *tz);\n";
    if(!strcmp(name,"stdatomic.h")) return
        "#ifndef __SCC_STDATOMIC_H\n#define __SCC_STDATOMIC_H\n"
        "#define _Atomic\n#define memory_order_relaxed 0\n#define memory_order_consume 1\n"
        "#define memory_order_acquire 2\n#define memory_order_release 3\n#define memory_order_acq_rel 4\n"
        "#define memory_order_seq_cst 5\n#define __ATOMIC_RELAXED 0\n#define __ATOMIC_CONSUME 1\n"
        "#define __ATOMIC_ACQUIRE 2\n#define __ATOMIC_RELEASE 3\n#define __ATOMIC_ACQ_REL 4\n#define __ATOMIC_SEQ_CST 5\n"
        "typedef int memory_order;\n"
        "typedef int atomic_bool; typedef char atomic_char; typedef signed char atomic_schar;\n"
        "typedef unsigned char atomic_uchar; typedef short atomic_short; typedef unsigned short atomic_ushort;\n"
        "typedef int atomic_int; typedef unsigned int atomic_uint; typedef long atomic_long;\n"
        "typedef unsigned long atomic_ulong; typedef long long atomic_llong; typedef unsigned long long atomic_ullong;\n"
        "typedef unsigned long atomic_size_t; typedef long atomic_ptrdiff_t;\n"
        "typedef struct { int __val; } atomic_flag;\n#define ATOMIC_FLAG_INIT { 0 }\n"
        "static void atomic_signal_fence(memory_order order) { (void)order; }\n"
        "static void atomic_thread_fence(memory_order order) { (void)order; }\n"
        "#if defined(__SCC_PE__) || defined(__SCC_MACHO__)\n"
        "#define __SCC_ATOMIC_LOCK() ((void)0)\n#define __SCC_ATOMIC_UNLOCK() ((void)0)\n"
        "#else\n"
        "#include <pthread.h>\n"
        "static pthread_mutex_t __scc_atomic_mx = PTHREAD_MUTEX_INITIALIZER;\n"
        "#define __SCC_ATOMIC_LOCK() ((void)pthread_mutex_lock(&__scc_atomic_mx))\n"
        "#define __SCC_ATOMIC_UNLOCK() ((void)pthread_mutex_unlock(&__scc_atomic_mx))\n"
        "#endif\n"
        "#define atomic_init(obj,val) (*(obj)=(val))\n"
        "#define atomic_is_lock_free(obj) ((void)(obj),1)\n"
        "#define atomic_load_explicit(obj,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av; __SCC_ATOMIC_LOCK(); __scc_av=*__scc_ap; __SCC_ATOMIC_UNLOCK(); __scc_av; })\n"
        "#define atomic_load(obj) atomic_load_explicit(obj,memory_order_seq_cst)\n"
        "#define atomic_store_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __SCC_ATOMIC_LOCK(); *__scc_ap=__scc_av; __SCC_ATOMIC_UNLOCK(); })\n"
        "#define atomic_store(obj,val) atomic_store_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_exchange_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __typeof__(*__scc_ap) __scc_ao; __SCC_ATOMIC_LOCK(); __scc_ao=*__scc_ap; *__scc_ap=__scc_av; __SCC_ATOMIC_UNLOCK(); __scc_ao; })\n"
        "#define atomic_exchange(obj,val) atomic_exchange_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_compare_exchange_strong_explicit(obj,exp,des,so,fo) ({ (void)(so); (void)(fo); __typeof__(obj) __scc_ap=(obj); __typeof__(exp) __scc_ae=(exp); __typeof__(*__scc_ap) __scc_ad=(des); int __scc_aok=0; __SCC_ATOMIC_LOCK(); if(*__scc_ap==*__scc_ae){*__scc_ap=__scc_ad;__scc_aok=1;}else{*__scc_ae=*__scc_ap;} __SCC_ATOMIC_UNLOCK(); __scc_aok; })\n"
        "#define atomic_compare_exchange_weak_explicit(obj,exp,des,so,fo) atomic_compare_exchange_strong_explicit(obj,exp,des,so,fo)\n"
        "#define atomic_compare_exchange_strong(obj,exp,des) atomic_compare_exchange_strong_explicit(obj,exp,des,memory_order_seq_cst,memory_order_seq_cst)\n"
        "#define atomic_compare_exchange_weak(obj,exp,des) atomic_compare_exchange_strong_explicit(obj,exp,des,memory_order_seq_cst,memory_order_seq_cst)\n"
        "#define atomic_fetch_add_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __typeof__(*__scc_ap) __scc_ao; __SCC_ATOMIC_LOCK(); __scc_ao=*__scc_ap; *__scc_ap=__scc_ao+__scc_av; __SCC_ATOMIC_UNLOCK(); __scc_ao; })\n"
        "#define atomic_fetch_sub_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __typeof__(*__scc_ap) __scc_ao; __SCC_ATOMIC_LOCK(); __scc_ao=*__scc_ap; *__scc_ap=__scc_ao-__scc_av; __SCC_ATOMIC_UNLOCK(); __scc_ao; })\n"
        "#define atomic_fetch_or_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __typeof__(*__scc_ap) __scc_ao; __SCC_ATOMIC_LOCK(); __scc_ao=*__scc_ap; *__scc_ap=__scc_ao|__scc_av; __SCC_ATOMIC_UNLOCK(); __scc_ao; })\n"
        "#define atomic_fetch_xor_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __typeof__(*__scc_ap) __scc_ao; __SCC_ATOMIC_LOCK(); __scc_ao=*__scc_ap; *__scc_ap=__scc_ao^__scc_av; __SCC_ATOMIC_UNLOCK(); __scc_ao; })\n"
        "#define atomic_fetch_and_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __typeof__(*__scc_ap) __scc_ao; __SCC_ATOMIC_LOCK(); __scc_ao=*__scc_ap; *__scc_ap=__scc_ao&__scc_av; __SCC_ATOMIC_UNLOCK(); __scc_ao; })\n"
        "#define atomic_fetch_nand_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __typeof__(*__scc_ap) __scc_ao; __SCC_ATOMIC_LOCK(); __scc_ao=*__scc_ap; *__scc_ap=~(__scc_ao&__scc_av); __SCC_ATOMIC_UNLOCK(); __scc_ao; })\n"
        "#define atomic_fetch_add(obj,val) atomic_fetch_add_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_fetch_sub(obj,val) atomic_fetch_sub_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_fetch_or(obj,val) atomic_fetch_or_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_fetch_xor(obj,val) atomic_fetch_xor_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_fetch_and(obj,val) atomic_fetch_and_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_fetch_nand(obj,val) atomic_fetch_nand_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_add_fetch_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __SCC_ATOMIC_LOCK(); *__scc_ap=*__scc_ap+__scc_av; __scc_av=*__scc_ap; __SCC_ATOMIC_UNLOCK(); __scc_av; })\n"
        "#define atomic_sub_fetch_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __SCC_ATOMIC_LOCK(); *__scc_ap=*__scc_ap-__scc_av; __scc_av=*__scc_ap; __SCC_ATOMIC_UNLOCK(); __scc_av; })\n"
        "#define atomic_or_fetch_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __SCC_ATOMIC_LOCK(); *__scc_ap=*__scc_ap|__scc_av; __scc_av=*__scc_ap; __SCC_ATOMIC_UNLOCK(); __scc_av; })\n"
        "#define atomic_xor_fetch_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __SCC_ATOMIC_LOCK(); *__scc_ap=*__scc_ap^__scc_av; __scc_av=*__scc_ap; __SCC_ATOMIC_UNLOCK(); __scc_av; })\n"
        "#define atomic_and_fetch_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __SCC_ATOMIC_LOCK(); *__scc_ap=*__scc_ap&__scc_av; __scc_av=*__scc_ap; __SCC_ATOMIC_UNLOCK(); __scc_av; })\n"
        "#define atomic_nand_fetch_explicit(obj,val,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __typeof__(*__scc_ap) __scc_av=(val); __SCC_ATOMIC_LOCK(); *__scc_ap=~(*__scc_ap&__scc_av); __scc_av=*__scc_ap; __SCC_ATOMIC_UNLOCK(); __scc_av; })\n"
        "#define atomic_add_fetch(obj,val) atomic_add_fetch_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_sub_fetch(obj,val) atomic_sub_fetch_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_or_fetch(obj,val) atomic_or_fetch_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_xor_fetch(obj,val) atomic_xor_fetch_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_and_fetch(obj,val) atomic_and_fetch_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_nand_fetch(obj,val) atomic_nand_fetch_explicit(obj,val,memory_order_seq_cst)\n"
        "#define atomic_flag_test_and_set_explicit(obj,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); int __scc_ao; __SCC_ATOMIC_LOCK(); __scc_ao=__scc_ap->__val; __scc_ap->__val=1; __SCC_ATOMIC_UNLOCK(); __scc_ao; })\n"
        "#define atomic_flag_test_and_set(obj) atomic_flag_test_and_set_explicit(obj,memory_order_seq_cst)\n"
        "#define atomic_flag_clear_explicit(obj,order) ({ (void)(order); __typeof__(obj) __scc_ap=(obj); __SCC_ATOMIC_LOCK(); __scc_ap->__val=0; __SCC_ATOMIC_UNLOCK(); })\n"
        "#define atomic_flag_clear(obj) atomic_flag_clear_explicit(obj,memory_order_seq_cst)\n"
        "#define __atomic_load_n(ptr,order) atomic_load_explicit(ptr,order)\n"
        "#define __atomic_store_n(ptr,val,order) atomic_store_explicit(ptr,val,order)\n"
        "#define __atomic_exchange_n(ptr,val,order) atomic_exchange_explicit(ptr,val,order)\n"
        "#define __atomic_fetch_add(ptr,val,order) atomic_fetch_add_explicit(ptr,val,order)\n"
        "#define __atomic_fetch_sub(ptr,val,order) atomic_fetch_sub_explicit(ptr,val,order)\n"
        "#define __atomic_fetch_or(ptr,val,order) atomic_fetch_or_explicit(ptr,val,order)\n"
        "#define __atomic_fetch_xor(ptr,val,order) atomic_fetch_xor_explicit(ptr,val,order)\n"
        "#define __atomic_fetch_and(ptr,val,order) atomic_fetch_and_explicit(ptr,val,order)\n"
        "#define __atomic_fetch_nand(ptr,val,order) atomic_fetch_nand_explicit(ptr,val,order)\n"
        "#define __atomic_add_fetch(ptr,val,order) atomic_add_fetch_explicit(ptr,val,order)\n"
        "#define __atomic_sub_fetch(ptr,val,order) atomic_sub_fetch_explicit(ptr,val,order)\n"
        "#define __atomic_or_fetch(ptr,val,order) atomic_or_fetch_explicit(ptr,val,order)\n"
        "#define __atomic_xor_fetch(ptr,val,order) atomic_xor_fetch_explicit(ptr,val,order)\n"
        "#define __atomic_and_fetch(ptr,val,order) atomic_and_fetch_explicit(ptr,val,order)\n"
        "#define __atomic_nand_fetch(ptr,val,order) atomic_nand_fetch_explicit(ptr,val,order)\n"
        "#define __atomic_compare_exchange_n(ptr,exp,des,weak,so,fo) ((void)(weak),atomic_compare_exchange_strong_explicit(ptr,exp,des,so,fo))\n"
        "#define __atomic_compare_exchange(ptr,exp,des,weak,so,fo) ((void)(weak),atomic_compare_exchange_strong_explicit(ptr,exp,des,so,fo))\n"
        "#define __atomic_signal_fence(order) ((void)(order))\n"
        "#define __atomic_thread_fence(order) ((void)(order))\n"
        "#endif\n";
    if(!strcmp(name,"windows.h")) return
        "#ifndef __SCC_WINDOWS_H\n#define __SCC_WINDOWS_H\n"
        "typedef void *PVOID;\ntypedef void *LPVOID;\ntypedef unsigned long ULONG_PTR;\n"
        "static PVOID __scc_InterlockedExchangePointer(PVOID volatile *t, PVOID v) { PVOID o = *t; *t = v; return o; }\n"
        "static PVOID __scc_InterlockedCompareExchangePointer(PVOID volatile *t, PVOID x, PVOID c) { PVOID o = *t; if (*t == c) *t = x; return o; }\n"
        "#define InterlockedExchangePointer(t,v) __scc_InterlockedExchangePointer((t),(v))\n"
        "#define InterlockedCompareExchangePointer(t,x,c) __scc_InterlockedCompareExchangePointer((t),(x),(c))\n"
        "#define InterlockedCompareExchangePointerAcquire(t,x,c) __scc_InterlockedCompareExchangePointer((t),(x),(c))\n"
        "#define InterlockedCompareExchangePointerRelease(t,x,c) __scc_InterlockedCompareExchangePointer((t),(x),(c))\n"
        "#endif\n";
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
        /* Quote include fallback: resolve against current working directory. */
        normalize_path(inc,out,cap);
        f=fopen(out,"rb");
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

static int line_has_unclosed_macro(const char *line){
    TokVec v=tokenize_pp(line,NULL);
    int i;
    for(i=0;i<v.n;i++){
        if(!is_id0(v.a[i].text[0])) continue;
        Macro *m=macro_find(v.a[i].text);
        if(!m || !m->is_func) continue;
        if(i+1>=v.n || strcmp(v.a[i+1].text,"(")!=0) continue;
        int depth=1, j;
        for(j=i+2;j<v.n && depth>0;j++){
            if(!strcmp(v.a[j].text,"(")) depth++;
            else if(!strcmp(v.a[j].text,")")) depth--;
        }
        if(depth>0){ tv_free_tokens(&v); return 1; }
    }
    tv_free_tokens(&v);
    return 0;
}

/* Return true when a physical line ends with a macro identifier and the next
   physical line begins with '('.  The macro call must be joined before a
   function-like macro (or an object macro expanding to one) is rescanned. */
static int line_macro_before_paren(const char *line, const char *next){
    int n, e;
    while(*next==' '||*next=='\t'||*next=='\r') next++;
    if(*next!='(') return 0;
    n=strlen(line);
    while(n>0 && (line[n-1]==' '||line[n-1]=='\t'||line[n-1]=='\r')) n--;
    e=n;
    while(e>0 && is_idc(line[e-1])) e--;
    if(e==n || !is_id0(line[e])) return 0;
    char *nm=xstrndup(line+e,n-e);
    Macro *m=macro_find(nm);
    int ok=m!=NULL;
    free(nm);
    return ok;
}

static void apply_line_marker(int newline, char *rest, int *logical_line,
                              const char **cur_file, const char *display){
    if(newline>0) *logical_line=newline-1;
    while(*rest==' '||*rest=='\t') rest++;
    if(*rest=='"'){
        PBuf fb; pb_init(&fb); char *r=rest+1;
        while(*r && *r!='"'){
            if(*r=='\\' && r[1]){ r++; pb_ch(&fb,*r++); }
            else pb_ch(&fb,*r++);
        }
        if(*r=='"' && fb.len>0){
            if(*cur_file!=display) free((void *)*cur_file);
            *cur_file=pb_take(&fb); pp_file=*cur_file;
        } else { free(fb.s); }
    }
}

static void process_text(const char *text, FILE *out, const char *display, int depth){
    if(depth>32){ pp_file=display; error("头文件包含层次过深"); return; }
    Cond stack[64]; int sp=0; int active=1; int logical_line=1;
    const char *prev_file=pp_file; pp_file=display;
    const char *cur_file=display;
    const char *p=text;
    int guard=0;
    while(*p || guard==0){
        guard=1;
        PBuf lb; pb_init(&lb);
        int span_s=0, span_c=0, span_esc=0, extra_lines=0;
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
            char *lead=lb.s; while(*lead==' '||*lead=='\t'||*lead=='\r') lead++;
            int need_more=span_s||span_c;
            if(!need_more && active && *lead!='#' &&
               (line_has_unclosed_macro(lb.s) || line_macro_before_paren(lb.s,p)))
                need_more=1;
            if(need_more){
                pb_ch(&lb,' ');
                if(!*p) break;
                extra_lines++;
                continue;
            }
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
            if(!dir[0]){
                /* ISO C null directive: a lone # is ignored. */
                fputs("\r\n",out);
            } else if(dir[0]>='0' && dir[0]<='9'){
                /* GNU line marker: # 200 "file" [flags...] */
                if(cur_active) apply_line_marker((int)strtol(dir,NULL,10),rest,
                                                &logical_line,&cur_file,display);
                fputs("\r\n",out);
            } else if(!strcmp(dir,"if") || !strcmp(dir,"ifdef") || !strcmp(dir,"ifndef")){
                int parent=active, cond=0;
                if(parent){
                    if(!strcmp(dir,"if")) cond=eval_if(rest,logical_line,cur_file,display);
                    else if(!strcmp(dir,"ifdef")){
                        char *r=rest; int a=0; while(r[a]&&is_idc(r[a])) a++; char *nm=xstrndup(r,a); cond=macro_find(nm)!=NULL || is_dynamic_predefined(nm); free(nm);
                    } else {
                        char *r=rest; int a=0; while(r[a]&&is_idc(r[a])) a++; char *nm=xstrndup(r,a); cond=macro_find(nm)==NULL && !is_dynamic_predefined(nm); free(nm);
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
                    int v=eval_if(rest,logical_line,cur_file,display);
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
                    PBuf ex; pb_init(&ex); expand_to_buf(rest,&ex,NULL,logical_line,cur_file);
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
                    PBuf ex; pb_init(&ex); expand_to_buf(rest,&ex,NULL,logical_line,cur_file);
                    char *s=ex.s; while(*s==' '||*s=='\t') s++;
                    char *endp=s;
                    long newline=strtol(s,&endp,10);
                    apply_line_marker((int)newline,endp,&logical_line,&cur_file,display);
                    free(ex.s);
                    fputs("\r\n",out);
                } else if(!strcmp(dir,"pragma")){
                    char *pr=rest;
                    while(*pr==' '||*pr=='\t') pr++;
                    if(!strncmp(pr,"once",4) && !is_idc(pr[4])){
                        once_add(display);
                    } else if(!strncmp(pr,"pack",4) && !is_idc(pr[4])){
                        char *q=pr+4;
                        while(*q==' '||*q=='\t') q++;
                        if(*q=='('){
                            q++;
                            while(*q==' '||*q=='\t') q++;
                            if(*q==')'){
                                scc_pp_pack_val=0;
                            } else if(!strncmp(q,"push",4) && !is_idc(q[4])){
                                q+=4; while(*q==' '||*q=='\t') q++;
                                if(scc_pp_pack_sp<32) scc_pp_pack_stack[scc_pp_pack_sp++]=scc_pp_pack_val;
                                if(*q==','){
                                    q++; int pv=(int)strtol(q,&q,10);
                                    if(pv==0||pv==1||pv==2||pv==4||pv==8||pv==16) scc_pp_pack_val=pv;
                                }
                            } else if(!strncmp(q,"pop",3) && !is_idc(q[3])){
                                if(scc_pp_pack_sp>0) scc_pp_pack_val=scc_pp_pack_stack[--scc_pp_pack_sp];
                                else scc_pp_pack_val=0;
                            } else {
                                int pv=(int)strtol(q,&q,10);
                                if(pv==0||pv==1||pv==2||pv==4||pv==8||pv==16) scc_pp_pack_val=pv;
                            }
                        }
                        fprintf(out,"__scc_pragma_pack_%d;\r\n",scc_pp_pack_val);
                        /* already emitted the logical line */
                        free(ln); logical_line += 1 + extra_lines; continue;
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
            PBuf ex; pb_init(&ex); expand_to_buf(ln,&ex,NULL,logical_line,cur_file);
            char *merged=concat_strings(ex.s);
            fwrite(merged,1,strlen(merged),out); fputs("\r\n",out); free(merged); free(ex.s);
        } else {
            fputs("\r\n",out);
        }
        free(ln);
        logical_line += 1 + extra_lines;
    }
    pp_file=prev_file;
}


/* Concatenate adjacent string literals (C translation phase 6).
 * Supports narrow, u8, L, u and U prefixes, merging mixed-prefix adjacent
 * literals into the widest encoding and preserving escape-boundary semantics
 * (e.g. "\x9" "0" must stay two characters, not become "\x90"). */
static int pp_hexval(int c){
    if(c>='0'&&c<='9') return c-'0';
    if(c>='a'&&c<='f') return c-'a'+10;
    if(c>='A'&&c<='F') return c-'A'+10;
    return -1;
}
static int pp_str_prefix(const char *s,int i,int *pref,int *qpos){
    if(i>0 && is_idc(s[i-1])) return 0;
    if(s[i]=='"'){ *pref=0; *qpos=i; return 1; }
    if(s[i]=='L' && s[i+1]=='"'){ *pref=1; *qpos=i+1; return 1; }
    if(s[i]=='u' && s[i+1]=='"'){ *pref=2; *qpos=i+1; return 1; }
    if(s[i]=='U' && s[i+1]=='"'){ *pref=3; *qpos=i+1; return 1; }
    if(s[i]=='u' && s[i+1]=='8' && s[i+2]=='"'){ *pref=4; *qpos=i+2; return 1; }
    return 0;
}
static void pp_emit_byte(PBuf *out,unsigned long v){
    char buf[8]; sprintf(buf,"\\%03o",(unsigned)(v&0xff)); pb_s(out,buf);
}
static void pp_emit_narrow_utf8(PBuf *out,unsigned long cp){
    if(cp<=0x7f) pp_emit_byte(out,cp);
    else if(cp<=0x7ff){ pp_emit_byte(out,0xc0|(cp>>6)); pp_emit_byte(out,0x80|(cp&0x3f)); }
    else if(cp<=0xffff){ pp_emit_byte(out,0xe0|(cp>>12)); pp_emit_byte(out,0x80|((cp>>6)&0x3f)); pp_emit_byte(out,0x80|(cp&0x3f)); }
    else if(cp<=0x10ffff){ pp_emit_byte(out,0xf0|(cp>>18)); pp_emit_byte(out,0x80|((cp>>12)&0x3f)); pp_emit_byte(out,0x80|((cp>>6)&0x3f)); pp_emit_byte(out,0x80|(cp&0x3f)); }
    else pp_emit_byte(out,cp);
}
static void pp_emit_wide_unit(PBuf *out,unsigned long v){
    char buf[32]; sprintf(buf,"\\x%lx",v&0xffffffffUL); pb_s(out,buf);
}
static void pp_emit_wide_cp(PBuf *out,int pref,unsigned long cp){
    if(pref==2){
        if(cp>0xffff && cp<=0x10ffffUL){
            unsigned long v=cp-0x10000UL;
            pp_emit_wide_unit(out,0xd800UL+(v>>10));
            pp_emit_wide_unit(out,0xdc00UL+(v&0x3ffUL));
        } else pp_emit_wide_unit(out,cp&0xffffUL);
    } else pp_emit_wide_unit(out,cp&0xffffffffUL);
}
static void pp_emit_cp(PBuf *out,int pref,unsigned long cp,int from_ucn){
    if(pref==1 || pref==2 || pref==3) pp_emit_wide_cp(out,pref,cp);
    else if(from_ucn) pp_emit_narrow_utf8(out,cp);
    else pp_emit_byte(out,cp);
}
static void pp_decode_segment(PBuf *out,int pref,const char *in,int len){
    int j=0;
    while(j<len){
        unsigned char b=(unsigned char)in[j];
        if(b=='\\' && j+1<len){
            int c=(unsigned char)in[++j];
            j++;
            if(c>='0'&&c<='7'){
                unsigned long v=(unsigned long)(c-'0'); int n=1;
                while(n<3 && j<len && in[j]>='0' && in[j]<='7'){ v=v*8+(unsigned long)(in[j++]-'0'); n++; }
                pp_emit_cp(out,pref,v,0);
                continue;
            }
            if(c=='x'){
                unsigned long v=0;
                while(j<len && pp_hexval((unsigned char)in[j])>=0){ v=v*16+(unsigned long)pp_hexval((unsigned char)in[j]); j++; }
                pp_emit_cp(out,pref,v,0);
                continue;
            }
            if(c=='u' || c=='U'){
                int need=(c=='u')?4:8, k, ok=1; unsigned long cp=0;
                for(k=0;k<need;k++){
                    int d=(j<len)?pp_hexval((unsigned char)in[j]):-1;
                    if(d<0){ ok=0; break; }
                    cp=cp*16+(unsigned long)d; j++;
                }
                pp_emit_cp(out,pref,ok?cp:(unsigned long)c,ok);
                continue;
            }
            {
                unsigned long v;
                switch(c){
                    case 'a': v=7; break; case 'b': v=8; break; case 'f': v=12; break;
                    case 'n': v=10; break; case 'r': v=13; break; case 't': v=9; break;
                    case 'v': v=11; break; case 'e': v=27; break; case '\\': v='\\'; break;
                    case '\'': v='\''; break; case '"': v='"'; break; case '?': v='?'; break;
                    default: v=(unsigned long)c; break;
                }
                pp_emit_cp(out,pref,v,0);
            }
            continue;
        }
        if(b<0x80){ pp_emit_cp(out,pref,(unsigned long)b,0); j++; continue; }
        if(pref==0 || pref==4){
            pp_emit_byte(out,b); j++; continue;
        }
        {
            int need=1, k; unsigned long cp;
            if((b&0xe0)==0xc0) need=2;
            else if((b&0xf0)==0xe0) need=3;
            else if((b&0xf8)==0xf0) need=4;
            if(need==1 || j+need>len){ pp_emit_wide_cp(out,pref,b); j++; continue; }
            for(k=1;k<need;k++){
                if(((unsigned char)in[j+k]&0xc0)!=0x80){ need=0; break; }
            }
            if(!need){ pp_emit_wide_cp(out,pref,b); j++; continue; }
            if(need==2) cp=((unsigned long)(b&0x1f)<<6)|((unsigned char)in[j+1]&0x3f);
            else if(need==3) cp=((unsigned long)(b&0x0f)<<12)|((unsigned long)((unsigned char)in[j+1]&0x3f)<<6)|((unsigned char)in[j+2]&0x3f);
            else cp=((unsigned long)(b&0x07)<<18)|((unsigned long)((unsigned char)in[j+1]&0x3f)<<12)|((unsigned long)((unsigned char)in[j+2]&0x3f)<<6)|((unsigned char)in[j+3]&0x3f);
            pp_emit_wide_cp(out,pref,cp);
            j+=need;
        }
    }
}
static const char *pp_pref_text(int pref){
    if(pref==1) return "L";
    if(pref==2) return "u";
    if(pref==3) return "U";
    if(pref==4) return "u8";
    return "";
}
static char *concat_strings(const char *s){
    PBuf out; pb_init(&out); int i=0,n=strlen(s);
    while(i<n){
        if(s[i]=='\''){
            pb_ch(&out,s[i++]);
            while(i<n){
                pb_ch(&out,s[i]);
                if(s[i]=='\\'&&i+1<n){ i++; pb_ch(&out,s[i++]); }
                else if(s[i]=='\''){ i++; break; }
                else i++;
            }
            continue;
        }
        {
            int pref0=0,qpos0=0;
            if(pp_str_prefix(s,i,&pref0,&qpos0)){
                const char *starts[64];
                int prefs[64], ilens[64], ends[64];
                int nseg=0, pos=i, first_j=0;
                while(nseg<64){
                    int pref=0,qpos=0;
                    if(!pp_str_prefix(s,pos,&pref,&qpos)) break;
                    int j=qpos+1, inner_start=j;
                    while(j<n){
                        if(s[j]=='\\' && j+1<n){ j+=2; continue; }
                        if(s[j]=='"') break;
                        j++;
                    }
                    int inner_len=j-inner_start;
                    int end=(j<n && s[j]=='"')?j+1:j;
                    starts[nseg]=s+i;
                    prefs[nseg]=pref; ilens[nseg]=inner_len; ends[nseg]=end;
                    (void)inner_start;
                    nseg++;
                    if(nseg==1) first_j=end;
                    pos=end;
                    int k=pos;
                    while(k<n && (s[k]==' '||s[k]=='\t')) k++;
                    if(k<n && pp_str_prefix(s,k,&pref,&qpos)){
                        pos=k; continue;
                    }
                    break;
                }
                if(nseg==1){
                    int k;
                    for(k=i;k<first_j && k<n;k++) pb_ch(&out,s[k]);
                    i=first_j;
                    continue;
                }
                int rpref=0;
                int q;
                for(q=0;q<nseg;q++){
                    if(prefs[q]==1){ rpref=1; break; }
                    if(prefs[q]==3 && rpref==0) rpref=3;
                    else if(prefs[q]==2 && rpref==0) rpref=2;
                    else if(prefs[q]==4 && rpref==0) rpref=4;
                }
                pb_s(&out,pp_pref_text(rpref)); pb_ch(&out,'"');
                pos=i;
                for(q=0;q<nseg;q++){
                    int pref=0,qpos=0, j;
                    if(!pp_str_prefix(s,pos,&pref,&qpos)) break;
                    int inner_start=qpos+1;
                    j=inner_start;
                    while(j<n){
                        if(s[j]=='\\' && j+1<n){ j+=2; continue; }
                        if(s[j]=='"') break;
                        j++;
                    }
                    pp_decode_segment(&out,rpref,s+inner_start,j-inner_start);
                    pos=(j<n && s[j]=='"')?j+1:j;
                    int k=pos;
                    while(k<n && (s[k]==' '||s[k]=='\t')) k++;
                    if(k<n && pp_str_prefix(s,k,&pref,&qpos)) pos=k;
                    else break;
                }
                pb_ch(&out,'"');
                i=pos;
                continue;
            }
        }
        pb_ch(&out,s[i++]);
    }
    return pb_take(&out);
}

FILE *preprocess_open(const char *fname){
    char *raw;
    pp_counter=0;
#if defined(SCC_TARGET_ELF)
    define_macro("__SCC_ELF__ 1", 1, "<builtin>");
#elif defined(SCC_TARGET_MACHO)
    define_macro("__SCC_MACHO__ 1", 1, "<builtin>");
#else
    define_macro("__SCC_PE__ 1", 1, "<builtin>");
#endif
    define_macro("__LP64__ 1", 1, "<builtin>");
    define_macro("__SIZEOF_POINTER__ 8", 1, "<builtin>");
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
    define_macro("__restrict restrict", 1, "<builtin>");
    define_macro("__restrict__ restrict", 1, "<builtin>");
    define_macro("__inline inline", 1, "<builtin>");
    define_macro("__inline__ inline", 1, "<builtin>");
    define_macro("__thread _Thread_local", 1, "<builtin>");
    define_macro("__const const", 1, "<builtin>");
    define_macro("__const__ const", 1, "<builtin>");
    define_macro("__volatile volatile", 1, "<builtin>");
    define_macro("__volatile__ volatile", 1, "<builtin>");
    define_macro("__signed signed", 1, "<builtin>");
    define_macro("__signed__ signed", 1, "<builtin>");
    define_macro("__alignof__ _Alignof", 1, "<builtin>");
    define_macro("__alignof _Alignof", 1, "<builtin>");
    define_macro("__builtin_expect(x,y) (x)", 1, "<builtin>");
    define_macro("__builtin_constant_p(x) 0", 1, "<builtin>");
    define_macro("__attribute(x)", 1, "<builtin>");
    define_macro("__extension__", 1, "<builtin>");
    define_macro("__has_include(x) 0", 1, "<builtin>");
    define_macro("__has_include_next(x) 0", 1, "<builtin>");
    if(pp_base_file) free(pp_base_file);
    pp_base_file=xstrdup(fname?fname:"");
    pp_time_ready=0;
    pp_counter=0;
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
