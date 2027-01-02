// 《自己动手写编译器、链接器》配套源代码

#include "scc.h"
TkWord* tk_hashtable[MAXKEY];	// 单词哈希表
DynArray tktable;				// 单词表中放置标识符，包括变量名,函数名,结构定义名
DynString tkstr;				// 单词字符串
int tkstr_wide;
int tkstr_enc;
DynString sourcestr;			// 单词源码字符串
int tkvalue;
long long tkvalue64;					// 单词值(单词为整型常量)
int tkint_long;					// 整型常量后缀: 0=int, 1=long, 2=long long
int tkint_unsigned;				// 整型常量带 u/U 后缀
int tkint_hex;					// 整型常量为十六进制/八进制/二进制
int tkfloat_kind;				// 浮点常量后缀: 0=double, 1=float, 2=long double
static int num_is_float;
char ch;						// 当前取到的源码字符
int token;						// 单词编码
int line_num;					// 行号


/***********************************************************
 * 功能: 将运算符、关键字、常量直接放入单词表
 * tp:	 单词指针											
 **********************************************************/
TkWord* tkword_direct_insert(TkWord* tp)
{
	int keyno;
	tp->sym_identifier = NULL;
	tp->sym_struct = NULL;
	dynarray_add(&tktable,tp);
	keyno = elf_hash(tp->spelling);
	tp->next = tk_hashtable[keyno];
	tk_hashtable[keyno] = tp;
	return tp;
}

/***********************************************************
 *	功能:	在单词表中查找单词
 *  p:		单词字符串指针
 *  keyno:	单词的哈希值
 **********************************************************/
TkWord* tkword_find(char *p, int keyno)
{
    TkWord *tp = NULL, *tp1;
    for (tp1 = tk_hashtable[keyno]; tp1; tp1 = tp1->next) 
	{
		if(!strcmp(p,tp1->spelling))
		{
			token = tp1->tkcode;
			tp = tp1;
		}
    }
	return tp;
}


/***********************************************************
 * 功能:	标识符插入单词表，先查找，查找不到再插入单词表
 * p:		单词字符串指针
 **********************************************************/
TkWord* tkword_insert(char *p)
{
    TkWord*  tp;
	int keyno;
    char   *s;
    char *end;
	int length;

    keyno = elf_hash(p);	
    tp = tkword_find(p,keyno);
	if(tp == NULL)
	{
		length = strlen(p);		
		tp = (TkWord*) mallocz (sizeof (TkWord) + length + 1);
		tp->next = tk_hashtable[keyno];	
		tk_hashtable[keyno] = tp;
		dynarray_add(&tktable,tp);
		tp->tkcode = tktable.count - 1;
		s = (char *) tp + sizeof (TkWord);
		tp->spelling = (char *) s;
		for (end = p + length; p < end;) 
		{
			*s++ = *p++;
		}
		*s = (char) '\0';
		
		tp->sym_identifier = NULL;
		tp->sym_struct = NULL;
	}
    return tp;
}

/***********************************************************
 * 功能:	判断c是否为字母(a-z,A-Z)或下划线(-)
 * c:		字符值
 **********************************************************/
int is_nodigit(char c)
{
    unsigned char u = (unsigned char)c;
    return (c >= 'a' && c <= 'z') ||
        (c >= 'A' && c <= 'Z') ||
        c == '_' || c == '$' ||
        (c != (char)-1 && u >= 0x80);
}

/***********************************************************
 * 功能:	判断c是否为数字
 * c:		字符值
 **********************************************************/
int is_digit(char c)
{
    return c >= '0' && c <= '9';
}

/***********************************************************
 * 功能:	从SC源文件中读取一个字符
 **********************************************************/
void getch()
{
	ch=getc(fin); //文件尾返回EOF，其它返回实际字节值		
}

/***********************************************************
 * 功能:	解析标识符
 **********************************************************/
void parse_identifier()
{
	dynstring_reset(&tkstr);
	dynstring_chcat(&tkstr,ch);
	getch();
	while(is_nodigit(ch) || is_digit(ch))
	{
		dynstring_chcat(&tkstr,ch);
		getch();
	}
	dynstring_chcat(&tkstr,'\0');
}

/***********************************************************
 * 功能:	解析整型常量
 **********************************************************/
static void num_append(char c)
{
	dynstring_chcat(&tkstr, c);
	dynstring_chcat(&sourcestr, c);
}

static void parse_num_common(int leading_dot)
{
	int is_float = 0;
	int suffix_len = 0;
	int kind = 0;
	int base = 10;
	unsigned long long val = 0;
	char numbuf[512];
	unsigned long long bits;
	char *q;
	int n;
	float fv;
	double dv;
	long double lv;

	num_is_float = 0;
	tkfloat_kind = 0;
	dynstring_reset(&tkstr);
	dynstring_reset(&sourcestr);

	if (leading_dot)
	{
		char first_dot = '.';
		(void)first_dot;
		num_append('.');
		is_float = 1;
		while (is_digit(ch))
		{
			num_append(ch);
			getch();
		}
	}
	else
	{
		char first = ch;
		num_append(ch);
		getch();
		if (first == '0' && (ch == 'x' || ch == 'X'))
		{
			num_append(ch);
			getch();
			while ((ch >= '0' && ch <= '9') ||
			       (ch >= 'a' && ch <= 'f') ||
			       (ch >= 'A' && ch <= 'F'))
			{
				num_append(ch);
				getch();
			}
			if (ch == '.')
			{
				is_float = 1;
				num_append(ch);
				getch();
				while ((ch >= '0' && ch <= '9') ||
				       (ch >= 'a' && ch <= 'f') ||
				       (ch >= 'A' && ch <= 'F'))
				{
					num_append(ch);
					getch();
				}
			}
			if (ch == 'p' || ch == 'P')
			{
				is_float = 1;
				num_append(ch);
				getch();
				if (ch == '+' || ch == '-')
				{
					num_append(ch);
					getch();
				}
				while (is_digit(ch))
				{
					num_append(ch);
					getch();
				}
			}
			if (is_float)
			{
				if (ch == 'f' || ch == 'F')
				{
					kind = 1;
					suffix_len = 1;
					num_append(ch);
					getch();
				}
				else if (ch == 'l' || ch == 'L')
				{
					kind = 2;
					suffix_len = 1;
					num_append(ch);
					getch();
				}
			}
			else
			{
				while (ch == 'u' || ch == 'U' || ch == 'l' || ch == 'L')
				{
					num_append(ch);
					getch();
				}
			}
		}
		else if (first == '0' && (ch == 'b' || ch == 'B'))
		{
			base = 2;
			num_append(ch);
			getch();
			while (ch == '0' || ch == '1' || ch == 'u' || ch == 'U' ||
			       ch == 'l' || ch == 'L')
			{
				num_append(ch);
				getch();
			}
		}
		else
		{
			while (is_digit(ch))
			{
				num_append(ch);
				getch();
			}
			if (ch == '.')
			{
				is_float = 1;
				num_append(ch);
				getch();
				while (is_digit(ch))
				{
					num_append(ch);
					getch();
				}
			}
			if (ch == 'e' || ch == 'E')
			{
				is_float = 1;
				num_append(ch);
				getch();
				if (ch == '+' || ch == '-')
				{
					num_append(ch);
					getch();
				}
				while (is_digit(ch))
				{
					num_append(ch);
					getch();
				}
			}
			if (!is_float && (ch == 'f' || ch == 'F'))
				is_float = 1;
			if (is_float)
			{
				if (ch == 'f' || ch == 'F')
				{
					kind = 1;
					suffix_len = 1;
					num_append(ch);
					getch();
				}
				else if (ch == 'l' || ch == 'L')
				{
					kind = 2;
					suffix_len = 1;
					num_append(ch);
					getch();
				}
			}
			else
			{
				while (ch == 'u' || ch == 'U' || ch == 'l' || ch == 'L')
				{
					num_append(ch);
					getch();
				}
			}
		}
	}

	if (leading_dot)
	{
		if (ch == 'e' || ch == 'E')
		{
			num_append(ch);
			getch();
			if (ch == '+' || ch == '-')
			{
				num_append(ch);
				getch();
			}
			while (is_digit(ch))
			{
				num_append(ch);
				getch();
			}
		}
		if (ch == 'f' || ch == 'F')
		{
			kind = 1;
			suffix_len = 1;
			num_append(ch);
			getch();
		}
		else if (ch == 'l' || ch == 'L')
		{
			kind = 2;
			suffix_len = 1;
			num_append(ch);
			getch();
		}
	}

	dynstring_chcat(&tkstr, '\0');
	dynstring_chcat(&sourcestr, '\0');

	if (is_float)
	{
		n = (int)strlen(tkstr.data);
		if (n - suffix_len >= (int)sizeof(numbuf))
			n = (int)sizeof(numbuf) - 1 + suffix_len;
		if (n > suffix_len)
			memcpy(numbuf, tkstr.data, n - suffix_len);
		numbuf[n - suffix_len] = '\0';
		if (kind == 1)
		{
			fv = (float)strtod(numbuf, NULL);
			bits = 0;
			memcpy(&bits, &fv, sizeof(fv));
			tkvalue64 = (long long)bits;
		}
		else if (kind == 2)
		{
			lv = strtold(numbuf, NULL);
			dv = (double)lv;
			bits = 0;
			memcpy(&bits, &dv, sizeof(dv));
			tkvalue64 = (long long)bits;
		}
		else
		{
			dv = strtod(numbuf, NULL);
			bits = 0;
			memcpy(&bits, &dv, sizeof(dv));
			tkvalue64 = (long long)bits;
		}
		tkvalue = (int)tkvalue64;
		tkint_long = 0;
		tkint_unsigned = 0;
		tkfloat_kind = kind;
		num_is_float = 1;
		return;
	}

	q = tkstr.data;
	if (q[0] == '0' && (q[1] == 'x' || q[1] == 'X'))
	{
		base = 16;
		q += 2;
	}
	else if (q[0] == '0' && (q[1] == 'b' || q[1] == 'B'))
	{
		base = 2;
		q += 2;
	}
	else if (q[0] == '0' && q[1] != '\0')
		base = 8;
	while (*q)
	{
		int d;
		if (*q >= '0' && *q <= '9') d = *q - '0';
		else if (*q >= 'a' && *q <= 'f') d = *q - 'a' + 10;
		else if (*q >= 'A' && *q <= 'F') d = *q - 'A' + 10;
		else break;
		if (d >= base)
			break;
		val = val * base + d;
		q++;
	}
	tkvalue = (int)val;
	tkint_hex = (base != 10);
	{
		int lcnt = 0;
		char *r;
		for (r = q; *r; r++)
		{
			if (*r == 'l' || *r == 'L')
				lcnt++;
		}
		tkint_long = lcnt >= 2 ? 2 : (lcnt == 1 ? 1 : 0);
		tkint_unsigned = (strchr(q, 'u') || strchr(q, 'U')) ? 1 : 0;
	}
	tkvalue64 = (long long)val;
}

void parse_num()
{
	parse_num_common(0);
}

/***********************************************************
  在这我们分析一下，如果我们支持GB2312字符集的话，确实没有什么太大问题，
  因为GB2312的码表范围从A1A0-FEFF，完全兼容ASCII，不会跟ASCII区的编码产生冲突，
  但是GBK8140-FEFE,如╘ AC5C会产生误判，将后一字节当成\\,错误警告。。。
  字符串中出现GBK中XX5C的字符会出现不认识的转义字符，错把5C当成\
 **********************************************************/
/***********************************************************
 * 功能:	解析字符常量、字符串常量
 * sep:		字符常量界符标识为单引号(')
			字符串常量界符标识为双引号(")
 * 说明:	tkstr_enc 在调用前设置：
 *			0 普通窄字符串/字符；1 L 宽字符；2 u char16_t；3 U char32_t；4 u8
 *			宽编码在 tkstr 中按小端码元保存（L/U 为 4 字节，u 为 2 字节），
 *			并附带一个零终止码元；窄编码保持 UTF-8/字节串并附带 NUL。
 **********************************************************/
static void str_append_unit(DynString *ds, unsigned long v, int bytes)
{
	int i;
	for (i = 0; i < bytes; i++)
		dynstring_chcat(ds, (char)((v >> (i * 8)) & 0xff));
}

static void str_emit_wide_cp(int enc, unsigned long cp, int is_char)
{
	if (enc == 1 || enc == 3)
	{
		str_append_unit(&tkstr, cp & 0xffffffffUL, 4);
	}
	else if (enc == 2)
	{
		if (cp > 0xffff && !is_char && cp <= 0x10ffffUL)
		{
			unsigned long v = cp - 0x10000UL;
			str_append_unit(&tkstr, 0xd800UL + (v >> 10), 2);
			str_append_unit(&tkstr, 0xdc00UL + (v & 0x3ffUL), 2);
		}
		else
		{
			str_append_unit(&tkstr, cp & 0xffffUL, 2);
		}
	}
}

static void str_emit_utf8_cp(unsigned long cp)
{
	if (cp <= 0x7f)
	{
		dynstring_chcat(&tkstr, (char)cp);
	}
	else if (cp <= 0x7ff)
	{
		dynstring_chcat(&tkstr, (char)(0xc0 | (cp >> 6)));
		dynstring_chcat(&tkstr, (char)(0x80 | (cp & 0x3f)));
	}
	else if (cp <= 0xffff)
	{
		dynstring_chcat(&tkstr, (char)(0xe0 | (cp >> 12)));
		dynstring_chcat(&tkstr, (char)(0x80 | ((cp >> 6) & 0x3f)));
		dynstring_chcat(&tkstr, (char)(0x80 | (cp & 0x3f)));
	}
	else if (cp <= 0x10ffff)
	{
		dynstring_chcat(&tkstr, (char)(0xf0 | (cp >> 18)));
		dynstring_chcat(&tkstr, (char)(0x80 | ((cp >> 12) & 0x3f)));
		dynstring_chcat(&tkstr, (char)(0x80 | ((cp >> 6) & 0x3f)));
		dynstring_chcat(&tkstr, (char)(0x80 | (cp & 0x3f)));
	}
	else
		error("非法的通用字符名");
}

void parse_string(char sep)
{
	int enc = tkstr_enc;
	int is_wide = (enc == 1 || enc == 2 || enc == 3);
	int is_char = (sep == '\'');
	char c;
	dynstring_reset(&tkstr);
	dynstring_reset(&sourcestr);
	dynstring_chcat(&sourcestr, sep);
	getch();
	for (;;)
	{
		if (ch == sep || ch == EOF)
			break;
		if (ch == '\\')
		{
			dynstring_chcat(&sourcestr, ch);
			getch();
			if (ch >= '0' && ch <= '7')
			{
				unsigned long val = 0;
				int n = 0;
				while (n < 3 && ch >= '0' && ch <= '7')
				{
					val = val * 8 + (unsigned long)(ch - '0');
					dynstring_chcat(&sourcestr, ch);
					getch();
					n++;
				}
				if (is_wide) str_emit_wide_cp(enc, val, is_char);
				else dynstring_chcat(&tkstr, (char)val);
				continue;
			}
			if (ch == 'x')
			{
				unsigned long val = 0;
				int got = 0;
				dynstring_chcat(&sourcestr, ch);
				getch();
				for (;;)
				{
					int d;
					if (ch >= '0' && ch <= '9') d = ch - '0';
					else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
					else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
					else break;
					val = val * 16 + (unsigned long)d;
					dynstring_chcat(&sourcestr, ch);
					getch();
					got++;
				}
				if (is_wide) str_emit_wide_cp(enc, val, is_char);
				else dynstring_chcat(&tkstr, (char)val);
				(void)got;
				continue;
			}
			if (ch == 'u' || ch == 'U')
			{
				int need = (ch == 'u') ? 4 : 8;
				int n = 0;
				unsigned long cp = 0;
				int valid = 1;
				dynstring_chcat(&sourcestr, ch);
				getch();
				while (n < need)
				{
					int d;
					if (ch >= '0' && ch <= '9') d = ch - '0';
					else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
					else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
					else { valid = 0; break; }
					cp = (cp << 4) | (unsigned long)d;
					dynstring_chcat(&sourcestr, ch);
					getch();
					n++;
				}
				if (valid && n == need)
				{
					if (is_wide) str_emit_wide_cp(enc, cp, is_char);
					else str_emit_utf8_cp(cp);
				}
				else
					error("非法的通用字符名转义");
				continue;
			}
			dynstring_chcat(&sourcestr, ch);
			switch (ch)
			{
			case 'a': c = '\a'; break;
			case 'b': c = '\b'; break;
			case 't': c = '\t'; break;
			case 'n': c = '\n'; break;
			case 'v': c = '\v'; break;
			case 'f': c = '\f'; break;
			case 'r': c = '\r'; break;
			case 'e': c = 27; break;
			case '\"': c = '\"'; break;
			case '\'': c = '\''; break;
			case '\\': c = '\\'; break;
			case '?': c = '?'; break;
			default:
				c = ch;
				break;
			}
			if (is_wide) str_emit_wide_cp(enc, (unsigned char)c, is_char);
			else dynstring_chcat(&tkstr, c);
			getch();
		}
		else
		{
			unsigned char b = (unsigned char)ch;
			if (is_wide && b >= 0x80)
			{
				unsigned char buf[4];
				int need = 1, got = 1, i;
				unsigned long cp;
				buf[0] = b;
				if ((b & 0xe0) == 0xc0) need = 2;
				else if ((b & 0xf0) == 0xe0) need = 3;
				else if ((b & 0xf8) == 0xf0) need = 4;
				if (need > 1)
				{
					for (i = 1; i < need; i++)
					{
						getch();
						if (ch == EOF || ch == sep || (unsigned char)ch < 0x80 || (unsigned char)ch >= 0xc0)
							break;
						buf[got++] = (unsigned char)ch;
					}
				}
				for (i = 0; i < got; i++)
					dynstring_chcat(&sourcestr, (char)buf[i]);
				if (got == need)
				{
					if (need == 2) cp = ((unsigned long)(buf[0] & 0x1f) << 6) | (buf[1] & 0x3f);
					else if (need == 3) cp = ((unsigned long)(buf[0] & 0x0f) << 12) | ((unsigned long)(buf[1] & 0x3f) << 6) | (buf[2] & 0x3f);
					else cp = ((unsigned long)(buf[0] & 0x07) << 18) | ((unsigned long)(buf[1] & 0x3f) << 12) | ((unsigned long)(buf[2] & 0x3f) << 6) | (buf[3] & 0x3f);
				}
				else cp = buf[0];
				str_emit_wide_cp(enc, cp, is_char);
				if (need == 1 || got == need)
					getch();
			}
			else
			{
				if (is_wide) str_emit_wide_cp(enc, (unsigned long)b, is_char);
				else dynstring_chcat(&tkstr, ch);
				dynstring_chcat(&sourcestr, ch);
				getch();
			}
		}
	}
	if (is_wide)
	{
		if (enc == 2) str_append_unit(&tkstr, 0, 2);
		else str_append_unit(&tkstr, 0, 4);
	}
	else
		dynstring_chcat(&tkstr, '\0');
	dynstring_chcat(&sourcestr, sep);
	dynstring_chcat(&sourcestr, '\0');
	getch();
}

/***********************************************************
 * 功能:	词法着色
 **********************************************************/
void color_token(int lex_state)
{
	HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
	char *p;
	switch(lex_state)
	{
	case LEX_NORMAL:
		{
			if(token >=  TK_IDENT)
				SetConsoleTextAttribute(h,FOREGROUND_INTENSITY);
			else if(token >= KW_CHAR)
				SetConsoleTextAttribute(h,FOREGROUND_GREEN|FOREGROUND_INTENSITY);
			else if(token >= TK_CINT)
				SetConsoleTextAttribute(h,FOREGROUND_RED|FOREGROUND_GREEN);
			else 
				SetConsoleTextAttribute(h,FOREGROUND_RED|FOREGROUND_INTENSITY);		
			p = get_tkstr(token);
			printf("%s",p);
			break;
		}
	case LEX_SEP:
		printf("%c",ch);
		break;
	}
}


/***********************************************************
 * 功能:	词法分析初始化
 **********************************************************/
void init_lex()
{
	TkWord* tp;
	static TkWord keywords[] = {
	{TK_PLUS,		NULL,	  "+",	NULL,	NULL},
	{TK_MINUS,		NULL,	  "-",	NULL,	NULL},
	{TK_STAR,		NULL,	  "*",	NULL,	NULL},
	{TK_DIVIDE,		NULL,	  "/",	NULL,	NULL},	
	{TK_MOD,		NULL,	  "%",	NULL,	NULL},
	{TK_EQ,			NULL,	  "==",	NULL,	NULL},
	{TK_NEQ,		NULL,	  "!=",	NULL,	NULL},
	{TK_LT,			NULL,	  "<",	NULL,	NULL},
	{TK_LEQ,		NULL,	  "<=",	NULL,	NULL},
	{TK_GT,			NULL,	  ">",	NULL,	NULL},
	{TK_GEQ,		NULL,	  ">=",	NULL,	NULL},
	{TK_ASSIGN,		NULL,	  "=",	NULL,	NULL},
	{TK_POINTSTO,	NULL,	  "->",	NULL,	NULL},
	{TK_DOT,		NULL,	  ".",	NULL,	NULL},
	{TK_AND,		NULL,	  "&",	NULL,	NULL},
	{TK_OPENPA,		NULL,	  "(",	NULL,	NULL},
	{TK_CLOSEPA,	NULL,	  ")",	NULL,	NULL},
	{TK_OPENBR,		NULL,	  "[",	NULL,	NULL},
	{TK_CLOSEBR,	NULL,	  "]",	NULL,	NULL},	
	{TK_BEGIN,		NULL,	  "{",	NULL,	NULL},
	{TK_END,		NULL,	  "}",	NULL,	NULL},
	{TK_SEMICOLON,	NULL,	  ";",	NULL,	NULL},
	{TK_COMMA,		NULL,	  ",",	NULL,	NULL},
	{TK_ELLIPSIS,	NULL,	"...",	NULL,	NULL},
	{TK_OR,		NULL,	"|",	NULL,	NULL},
	{TK_XOR,		NULL,	"^",	NULL,	NULL},
	{TK_SHL,		NULL,	"<<",	NULL,	NULL},
	{TK_SHR,		NULL,	">>",	NULL,	NULL},
	{TK_NOT,		NULL,	"!",	NULL,	NULL},
	{TK_TILDE,	NULL,	"~",	NULL,	NULL},
	{TK_AND_AND,	NULL,	"&&",	NULL,	NULL},
	{TK_OR_OR,	NULL,	"||",	NULL,	NULL},
	{TK_INC,		NULL,	"++",	NULL,	NULL},
	{TK_DEC,		NULL,	"--",	NULL,	NULL},
	{TK_ADDEQ,	NULL,	"+=",	NULL,	NULL},
	{TK_SUBEQ,	NULL,	"-=",	NULL,	NULL},
	{TK_MULEQ,	NULL,	"*=",	NULL,	NULL},
	{TK_DIVEQ,	NULL,	"/=",	NULL,	NULL},
	{TK_MODEQ,	NULL,	"%=",	NULL,	NULL},
	{TK_ANDEQ,	NULL,	"&=",	NULL,	NULL},
	{TK_OREQ,	NULL,	"|=",	NULL,	NULL},
	{TK_XOREQ,	NULL,	"^=",	NULL,	NULL},
	{TK_SHLEQ,	NULL,	"<<=",	NULL,	NULL},
	{TK_SHREQ,	NULL,	">>=",	NULL,	NULL},
	{TK_QUESTION,	NULL,	"?",	NULL,	NULL},
	{TK_COLON,	NULL,	":",	NULL,	NULL},
	{TK_EOF,		NULL,	 "End_Of_File",	NULL,	NULL},
                     	     	     
	{TK_CINT,		NULL,	 	"整型常量",	NULL,	NULL},        
	{TK_CFLOAT,		NULL,	 	"浮点常量",	NULL,	NULL},        
	{TK_CCHAR,		NULL,		"字符常量",	NULL,	NULL},        
	{TK_CSTR,		NULL,		"字符串常量",	NULL,	NULL},	      
                     	     	     	  	
	{KW_CHAR,		NULL,		"char",	NULL,	NULL},
	{KW_SHORT,		NULL,		"short",	NULL,	NULL},
	{KW_INT,		NULL,		"int",	NULL,	NULL},
	{KW_VOID,		NULL,		"void",	NULL,	NULL},	
	{KW_STRUCT,		NULL,		"struct",	NULL,	NULL},
                     	     	     	  	
	{KW_IF,			NULL,		"if"	,	NULL,	NULL},  
	{KW_ELSE,		NULL,		"else",	NULL,	NULL},  
	{KW_FOR,		NULL,		"for",	NULL,	NULL},  
	{KW_WHILE,	NULL,		"while",	NULL,	NULL},
	{KW_DO,		NULL,		"do",	NULL,	NULL},
	{KW_CONTINUE,	NULL,		"continue",	NULL,	NULL},
	{KW_BREAK,		NULL,		"break",	NULL,	NULL},    
	{KW_RETURN,		NULL,		"return",	NULL,	NULL},
	{KW_SIZEOF,		NULL,		"sizeof",	NULL,	NULL},
	{KW_ALIGN,		NULL,		"__align",	NULL,	NULL},
	{KW_CDECL,		NULL,		"__cdecl",	NULL,	NULL},
	{KW_STDCALL,	NULL,		"__stdcall",	NULL,	NULL},
	{KW_TYPEDEF,	NULL,		"typedef",	NULL,	NULL},
	{KW_STATIC,	NULL,		"static",	NULL,	NULL},
	{KW_EXTERN,	NULL,		"extern",	NULL,	NULL},
	{KW_ENUM,	NULL,		"enum",	NULL,	NULL},
	{KW_UNION,	NULL,		"union",	NULL,	NULL},
	{KW_CONST,	NULL,		"const",	NULL,	NULL},
	{KW_VOLATILE,	NULL,		"volatile",	NULL,	NULL},
	{KW_RESTRICT,	NULL,		"restrict",	NULL,	NULL},
	{KW_SIGNED,	NULL,		"signed",	NULL,	NULL},
	{KW_UNSIGNED,	NULL,		"unsigned",	NULL,	NULL},
	{KW_LONG,	NULL,		"long",	NULL,	NULL},
	{KW_FLOAT,	NULL,		"float",	NULL,	NULL},
	{KW_DOUBLE,	NULL,		"double",	NULL,	NULL},
	{KW_GOTO,	NULL,		"goto",	NULL,	NULL},
	{KW_SWITCH,	NULL,		"switch",	NULL,	NULL},
	{KW_CASE,	NULL,		"case",	NULL,	NULL},
	{KW_DEFAULT,	NULL,		"default",	NULL,	NULL},
	{KW_GENERIC,	NULL,		"_Generic",	NULL,	NULL},
	{KW_STATIC_ASSERT,	NULL,	"_Static_assert",	NULL,	NULL},
	{KW_TYPEOF,	NULL,	"typeof",	NULL,	NULL},
	{KW_TYPEOF_ALT,	NULL,	"__typeof__",	NULL,	NULL},
	{KW_TYPEOF_ALT2,	NULL,	"__typeof",	NULL,	NULL},
	{KW_INLINE,	NULL,	"inline",	NULL,	NULL},
	{KW_NORETURN,	NULL,	"_Noreturn",	NULL,	NULL},
	{KW_THREAD_LOCAL,	NULL,	"_Thread_local",	NULL,	NULL},
	{KW_AUTO,	NULL,	"auto",	NULL,	NULL},
	{KW_REGISTER,	NULL,	"register",	NULL,	NULL},
	{KW_ALIGNOF,	NULL,	"_Alignof",	NULL,	NULL},
	{KW_ALIGNAS,	NULL,	"_Alignas",	NULL,	NULL},
	{KW_ATOMIC,	NULL,	"_Atomic",	NULL,	NULL},
	{KW_BOOL,	NULL,	"_Bool",	NULL,	NULL},
	{KW_ATTRIBUTE,	NULL,	"__attribute__",	NULL,	NULL},
	{KW_SCC_PACK_0,	NULL,	"__scc_pragma_pack_0",	NULL,	NULL},
	{KW_SCC_PACK_1,	NULL,	"__scc_pragma_pack_1",	NULL,	NULL},
	{KW_SCC_PACK_2,	NULL,	"__scc_pragma_pack_2",	NULL,	NULL},
	{KW_SCC_PACK_4,	NULL,	"__scc_pragma_pack_4",	NULL,	NULL},
	{KW_SCC_PACK_8,	NULL,	"__scc_pragma_pack_8",	NULL,	NULL},
	{KW_SCC_PACK_16,	NULL,	"__scc_pragma_pack_16",	NULL,	NULL},
	{0,				NULL,	NULL,	NULL,		NULL}
	};

	dynarray_init(&tktable,8);
    for (tp = &keywords[0]; tp->spelling != NULL; tp++)
			tkword_direct_insert(tp);	
		
}

/***********************************************************
 *  功能:	忽略空格,TAB及回车 
 **********************************************************/
void skip_white_space()
{
	while(ch==' ' || ch=='\t' || ch=='\r' || ch=='\f' || ch=='\v')      // 忽略空格、TAB、换页符
	{			
		if (ch == '\r') 
		{
            getch();
            if (ch != '\n')
                return;
            line_num++;	
        } 
		else
		printf("%c",ch); //这句话，决定是否打印空格，如果不输出空格，源码中空格将被去掉，所有源码挤在一起
		getch();
	}

}

/***********************************************************
 *  功能:	预处理，忽略分隔符及注释
 **********************************************************/
/* 跳过当前行剩余字符（处理 CRLF 与行号） */
static void skip_directive_line()
{
	while(ch != EOF && ch != '\r' && ch != '\n')
		getch();
	if(ch == '\r')
	{
		getch();
		if(ch == '\n')
		{
			line_num++;
			getch();
		}
	}
	else if(ch == '\n')
	{
		line_num++;
		getch();
	}
}

/* 最小预处理指令入口：当前支持忽略 #include 行，
 * 其它指令给出明确错误，避免静默改变程序语义。 */
static void handle_directive()
{
	char word[64];
	int n = 0;
	getch(); /* 跳过 '#' */
	while(ch == ' ' || ch == '\t')
		getch();
	while((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_')
	{
		if(n < (int)sizeof(word) - 1)
			word[n++] = (char)ch;
		getch();
	}
	word[n] = '\0';
	if(strcmp(word, "include") == 0)
	{
		skip_directive_line();
		return;
	}
	error("暂不支持的预处理指令:#%s", word);
}

void preprocess()
{
	while(1)
	{
		if(ch == '#')
		{
			handle_directive();
			continue;
		}
		if(ch==' ' || ch=='\t' || ch=='\r' || ch=='\f' || ch=='\v')
		  skip_white_space();
		else if(ch == '/')
		{
			// 向前多读一个字节看是否是注释开始符，猜错了把多读的字符再放回去
			getch();
			if(ch == '*')
			{
				parse_comment();
			}
			else if(ch == '/')
			{
				while(ch != '\n' && ch != EOF)
					getch();
				if(ch == '\n')
				{
					line_num++;
					getch();
				}
			}
			else
			{
				ungetc(ch,fin); //把一个字符退回到输入流中
				ch = '/';
				break;
			}
		}
		else
			break;
	}	
}

/***********************************************************
 *  功能:	解析注释
 **********************************************************/
void parse_comment()
{	
	getch();
	do
	{
		do
		{
			if(ch == '\n' || ch == '*' || ch == CH_EOF)
				break;
			else
				getch();
		}while(1);
		if(ch == '\n')
		{
			line_num++;
			getch();
		}
		else if(ch == '*')
		{
			getch();
			if(ch == '/')
			{
				getch();
				return;
			}
		}
		else
		{
			error("一直到文件尾未看到配对的注释结束符");
			return;
		}
	}while(1);
}

/***********************************************************
 *  功能:	取单词
 **********************************************************/

typedef struct SavedToken
{
	int code;
	int value;
	long long value64;
	char *data;
	int count;
	int wide;
	int enc;
	int num_long;
	int num_unsigned;
	int num_hex;
	int float_kind;
} SavedToken;

static SavedToken *cap_tokens;
static int cap_n, cap_cap;
static int cap_active;
typedef struct PlayFrame { SavedToken *tokens; int n, pos; } PlayFrame;
static PlayFrame play_frames[16];
static int play_sp;

static SavedToken cap_clone_token(SavedToken *src)
{
    SavedToken d;
    d = *src;
    if (src->data) {
        d.data = (char *)malloc(src->count + 1);
        if (!d.data) error("内存分配失败");
        memcpy(d.data, src->data, src->count);
        d.data[src->count] = 0;
    }
    return d;
}

static void cap_record_current(void)
{
	SavedToken *st;
	if (cap_n >= cap_cap)
	{
		cap_cap = cap_cap ? cap_cap * 2 : 32;
		cap_tokens = (SavedToken *)realloc(cap_tokens, cap_cap * sizeof(SavedToken));
		if (!cap_tokens)
			error("内存分配失败");
	}
	st = &cap_tokens[cap_n++];
	st->code = token;
	st->value = tkvalue;
	st->value64 = tkvalue64;
	st->data = NULL;
	st->count = 0;
	st->wide = tkstr_wide;
	st->enc = tkstr_enc;
	st->num_long = tkint_long;
	st->num_unsigned = tkint_unsigned;
	st->num_hex = tkint_hex;
	st->float_kind = tkfloat_kind;
	if (token == TK_CSTR || token == TK_CCHAR)
	{
		st->count = tkstr.count;
		st->data = (char *)malloc(st->count + 1);
		if (!st->data)
			error("内存分配失败");
		memcpy(st->data, tkstr.data, st->count);
		st->data[st->count] = 0;
	}
}

static void cap_restore_token(SavedToken *st)
{
	int i;
	token = st->code;
	tkvalue = st->value;
	tkvalue64 = st->value64;
	tkstr_wide = st->wide;
	tkstr_enc = st->enc;
	tkint_long = st->num_long;
	tkint_unsigned = st->num_unsigned;
	tkint_hex = st->num_hex;
	tkfloat_kind = st->float_kind;
	if (st->data)
	{
		dynstring_reset(&tkstr);
		for (i = 0; i < st->count; i++)
			dynstring_chcat(&tkstr, (unsigned char)st->data[i]);
	}
}

void tok_capture_begin(void)
{
	int i;
	for (i = 0; i < cap_n; i++)
		free(cap_tokens[i].data);
	cap_n = 0;
	cap_active = 1;
	cap_record_current();
}

void tok_capture_stop(void)
{
	cap_active = 0;
}

void tok_capture_rewind(void)
{
	int i;
	cap_active = 0;
	if (cap_n <= 0)
		return;
	if (play_sp >= 16) {
		/* discard oldest? should not happen for this grammar */
		for (i = 0; i < play_frames[0].n; i++) free(play_frames[0].tokens[i].data);
		free(play_frames[0].tokens);
		memmove(&play_frames[0], &play_frames[1], sizeof(PlayFrame) * (play_sp - 1));
		play_sp--;
	}
	{
		SavedToken *copy = (SavedToken *)malloc(sizeof(SavedToken) * cap_n);
		if (!copy) error("内存分配失败");
		for (i = 0; i < cap_n; i++)
			copy[i] = cap_clone_token(&cap_tokens[i]);
		play_frames[play_sp].tokens = copy;
		play_frames[play_sp].n = cap_n;
		play_frames[play_sp].pos = 1;
		play_sp++;
	}
	cap_restore_token(&cap_tokens[0]);
}

int tok_capture_count(void) { return cap_n; }
int tok_capture_code(int i) { return (i >= 0 && i < cap_n) ? cap_tokens[i].code : TK_EOF; }
int tok_capture_value(int i) { return (i >= 0 && i < cap_n) ? cap_tokens[i].value : 0; }
int tok_capture_strcount(int i) { return (i >= 0 && i < cap_n) ? cap_tokens[i].count : 0; }
int tok_capture_wide(int i) { return (i >= 0 && i < cap_n) ? cap_tokens[i].wide : 0; }
int tok_capture_enc(int i) { return (i >= 0 && i < cap_n) ? cap_tokens[i].enc : 0; }

typedef struct TokSnap
{
	SavedToken *tokens;
	int n;
} TokSnap;

static SavedToken snap_make_current(void)
{
	SavedToken st;
	st.code = token;
	st.value = tkvalue;
	st.value64 = tkvalue64;
	st.data = NULL;
	st.count = 0;
	st.wide = tkstr_wide;
	st.enc = tkstr_enc;
	st.num_long = tkint_long;
	st.num_unsigned = tkint_unsigned;
	st.num_hex = tkint_hex;
	st.float_kind = tkfloat_kind;
	if (token == TK_CSTR || token == TK_CCHAR)
	{
		st.count = tkstr.count;
		st.data = (char *)malloc(st.count + 1);
		if (!st.data)
			error("内存分配失败");
		memcpy(st.data, tkstr.data, st.count);
		st.data[st.count] = 0;
	}
	return st;
}

void *tok_capture_save(int keep)
{
	TokSnap *snap;
	int i;
	if (keep < 0)
		keep = 0;
	if (keep > cap_n)
		keep = cap_n;
	snap = (TokSnap *)malloc(sizeof(TokSnap));
	if (!snap)
		error("内存分配失败");
	snap->n = keep;
	snap->tokens = keep ? (SavedToken *)malloc(sizeof(SavedToken) * keep) : NULL;
	if (keep && !snap->tokens)
		error("内存分配失败");
	for (i = 0; i < keep; i++)
		snap->tokens[i] = cap_clone_token(&cap_tokens[i]);
	return snap;
}

int tok_snap_count(void *p)
{
	TokSnap *snap = (TokSnap *)p;
	return snap ? snap->n : 0;
}

void tok_snap_replay_tail(void *p)
{
	TokSnap *snap = (TokSnap *)p;
	SavedToken *copy;
	int i, n;
	if (!snap || snap->n <= 0)
		return;
	if (play_sp >= 16)
	{
		for (i = 0; i < play_frames[0].n; i++)
			free(play_frames[0].tokens[i].data);
		free(play_frames[0].tokens);
		memmove(&play_frames[0], &play_frames[1], sizeof(PlayFrame) * (play_sp - 1));
		play_sp--;
	}
	n = snap->n + 1;
	copy = (SavedToken *)malloc(sizeof(SavedToken) * n);
	if (!copy)
		error("内存分配失败");
	for (i = 0; i < snap->n; i++)
		copy[i] = cap_clone_token(&snap->tokens[i]);
	copy[snap->n] = snap_make_current();
	play_frames[play_sp].tokens = copy;
	play_frames[play_sp].n = n;
	play_frames[play_sp].pos = 1;
	play_sp++;
	cap_restore_token(&copy[0]);
}

void tok_snap_replay_delimited(void *p, int term)
{
	TokSnap *snap = (TokSnap *)p;
	SavedToken *copy;
	int i, n;
	if (!snap || snap->n <= 0)
		return;
	if (play_sp >= 16)
	{
		for (i = 0; i < play_frames[0].n; i++)
			free(play_frames[0].tokens[i].data);
		free(play_frames[0].tokens);
		memmove(&play_frames[0], &play_frames[1], sizeof(PlayFrame) * (play_sp - 1));
		play_sp--;
	}
	n = snap->n + 2;
	copy = (SavedToken *)malloc(sizeof(SavedToken) * n);
	if (!copy)
		error("内存分配失败");
	for (i = 0; i < snap->n; i++)
		copy[i] = cap_clone_token(&snap->tokens[i]);
	memset(&copy[snap->n], 0, sizeof(SavedToken));
	copy[snap->n].code = term;
	copy[snap->n + 1] = snap_make_current();
	play_frames[play_sp].tokens = copy;
	play_frames[play_sp].n = n;
	play_frames[play_sp].pos = 1;
	play_sp++;
	cap_restore_token(&copy[0]);
}

/* 结束 tok_snap_replay_delimited：当前 token 是合成终止符，
 * 恢复调用前的真实 token，下次 get_token 继续原词法流。 */
void tok_snap_finish_delimited(void)
{
	PlayFrame *fr;
	if (play_sp <= 0)
		return;
	fr = &play_frames[play_sp - 1];
	if (fr->pos < fr->n)
	{
		cap_restore_token(&fr->tokens[fr->pos]);
		fr->pos++;
	}
}

void tok_snap_free(void *p)
{
	TokSnap *snap = (TokSnap *)p;
	int i;
	if (!snap)
		return;
	for (i = 0; i < snap->n; i++)
		free(snap->tokens[i].data);
	free(snap->tokens);
	free(snap);
}

void get_token()
{
	while (play_sp > 0)
	{
		PlayFrame *fr = &play_frames[play_sp - 1];
		if (fr->pos < fr->n)
		{
			cap_restore_token(&fr->tokens[fr->pos++]);
			if (cap_active)
				cap_record_current();
			syntax_indent();
			return;
		}
		{
			int i;
			for (i = 0; i < fr->n; i++)
				free(fr->tokens[i].data);
			free(fr->tokens);
		}
		play_sp--;
	}
	preprocess();
	tkstr_enc = 0;
	tkstr_wide = 0;
	if ((unsigned char)ch >= 0x80 && ch != (char)-1)
	{
		TkWord* tp;
		parse_identifier();
		tp = tkword_insert(tkstr.data);
		token = tp->tkcode;
		if (cap_active)
			cap_record_current();
		syntax_indent();
		return;
	}
	switch(ch) 
	{
    case 'a': case 'b': case 'c': case 'd': case 'e': case 'f': case 'g': 
    case 'h': case 'i': case 'j': case 'k': case 'l': case 'm': case 'n': 
    case 'o': case 'p': case 'q': case 'r': case 's': case 't':
    case 'u': case 'v': case 'w': case 'x': case 'y': case 'z':
    case 'A': case 'B': case 'C': case 'D': case 'E': case 'F': case 'G': 
    case 'H': case 'I': case 'J': case 'K': case 'L': case 'M': case 'N': 
    case 'O': case 'P': case 'Q': case 'R': case 'S': case 'T':
    case 'U': case 'V': case 'W': case 'X': case 'Y': case 'Z': 
    case '_': case '$':
		{
			TkWord* tp;
			int pref = 0;
			parse_identifier();
			if (tkstr.data[0] == 'L' && tkstr.data[1] == '\0') pref = 1;
			else if (tkstr.data[0] == 'u' && tkstr.data[1] == '\0') pref = 2;
			else if (tkstr.data[0] == 'U' && tkstr.data[1] == '\0') pref = 3;
			else if (tkstr.data[0] == 'u' && tkstr.data[1] == '8' && tkstr.data[2] == '\0') pref = 4;
			if (pref && ((pref == 4 && ch == '"') ||
			             (pref != 4 && (ch == '\'' || ch == '"'))))
			{
				char quote = ch;
				tkstr_enc = pref;
				tkstr_wide = (pref == 1);
				parse_string(quote);
				token = (quote == '\'') ? TK_CCHAR : TK_CSTR;
				if (token == TK_CCHAR)
				{
					if (pref == 2)
					{
						unsigned short uval = (unsigned short)((unsigned char)tkstr.data[0] |
							((unsigned short)(unsigned char)tkstr.data[1] << 8));
						tkvalue = (int)uval;
					}
					else
					{
						int ival;
						memcpy(&ival, tkstr.data, 4);
						tkvalue = ival;
					}
				}
				break;
			}
			tp = tkword_insert(tkstr.data);
			token = tp->tkcode;
			break;
		}
    case '0': case '1': case '2': case '3':
    case '4': case '5': case '6': case '7':
    case '8': case '9':
		parse_num();
		token = num_is_float ? TK_CFLOAT : TK_CINT;
		break;
    case '+':
		getch();
		if(ch == '+') { token = TK_INC; getch(); }
		else if(ch == '=') { token = TK_ADDEQ; getch(); }
		else token = TK_PLUS;
		break;
	case '-':
		getch();
		if(ch == '>')
		{			
		    token = TK_POINTSTO;
			getch();
		}
		else if(ch == '-') { token = TK_DEC; getch(); }
		else if(ch == '=') { token = TK_SUBEQ; getch(); }
		else token = TK_MINUS;
		break;
	case '/':
		getch();
		if(ch == '=') { token = TK_DIVEQ; getch(); }
		else { token = TK_DIVIDE; }
		break;
	case '%':
		getch();
		if(ch == '=') { token = TK_MODEQ; getch(); }
		else token = TK_MOD;
		break;
	case '=':
		getch();
		if(ch == '=')
		{
			token = TK_EQ;
			getch();
		}
		else
			token = TK_ASSIGN;
		break;
	case '!':
		getch();
		if(ch == '=') { token = TK_NEQ; getch(); }
		else token = TK_NOT;
		break;
	case '~':
		token = TK_TILDE; getch();
		break;
	case '^':
		getch();
		if(ch == '=') { token = TK_XOREQ; getch(); }
		else token = TK_XOR;
		break;
	case '<':
		getch();
		if(ch == '=')
		{
			token = TK_LEQ;
			getch();
		}
		else if(ch == '<')
		{
			getch();
			if(ch == '=') { token = TK_SHLEQ; getch(); }
			else token = TK_SHL;
		}
		else
			token = TK_LT;
		break;
	case '>':
		getch();
		if(ch == '=')
		{
			token = TK_GEQ;
			getch();
		}
		else if(ch == '>')
		{
			getch();
			if(ch == '=') { token = TK_SHREQ; getch(); }
			else token = TK_SHR;
		}
		else
			token = TK_GT;
		break;
	case '.':
		getch();
		if(is_digit(ch))
		{
			parse_num_common(1);
			token = num_is_float ? TK_CFLOAT : TK_CINT;
		}
		else if(ch == '.')
		{
			getch();
			if(ch != '.')
			  error("省略号拼写错误");	
			else
			  token = TK_ELLIPSIS;
			getch();
		}
		else
		{
			token = TK_DOT;
		}		
		break;
	case '&':
		getch();
		if(ch == '&') { token = TK_AND_AND; getch(); }
		else if(ch == '=') { token = TK_ANDEQ; getch(); }
		else token = TK_AND;
		break;
	case '|':
		getch();
		if(ch == '|') { token = TK_OR_OR; getch(); }
		else if(ch == '=') { token = TK_OREQ; getch(); }
		else token = TK_OR;
		break;
	case ';':
		token = TK_SEMICOLON;
		getch();
		break;
	case ']':
		token = TK_CLOSEBR;
		getch();
		break;
	case '}':
		token = TK_END;
		getch();
		break;
	case ')':
		token = TK_CLOSEPA;
		getch();
		break;
	case '[':
		token = TK_OPENBR;
		getch();
		break;
	case '{':
		token = TK_BEGIN;
		getch();
		break;
	case ',':
		token = TK_COMMA;
		getch();
		break;
	case '(':
		token = TK_OPENPA;
		getch();
		break;
	case '?':
		token = TK_QUESTION;
		getch();
		break;
	case ':':
		token = TK_COLON;
		getch();
		break;
	case '*':
		getch();
		if(ch == '=') { token = TK_MULEQ; getch(); }
		else token = TK_STAR;
		break;
    case '\'':
		parse_string(ch);
		token = TK_CCHAR;
		tkvalue = *(char *)tkstr.data;
		break;
    case '\"': 
		{   
			parse_string(ch);
			token = TK_CSTR;
            break;
		}
	case EOF:
		token = TK_EOF;
		break;
    default:
        error("不认识的字符:\\x%02x", ch); //上面字符以外的字符，只允许出现在源码字符串，不允许出现的源码的其它位置
		getch();
        break;
    }
	if (cap_active)
		cap_record_current();
	syntax_indent();
}


/***********************************************************
 * 功能:	取得单词v所代表的源码字符串，错误提示用
 * v:		单词编号
 **********************************************************/
char *get_tkstr(int v)
{
	if(v > tktable.count)
		return NULL;
	else if(v >= TK_CINT && v <= TK_CSTR)
		return sourcestr.data;
	else
		return ((TkWord*)tktable.data[v])->spelling;
}

/***********************************************************
 *  功能:	词法分析测试
 **********************************************************/
void test_lex()
{
	do
	{
		get_token();
		color_token(LEX_NORMAL);
	}while(token != TK_EOF);
	printf("\n\n代码行数: %d行\n\n",line_num);
}