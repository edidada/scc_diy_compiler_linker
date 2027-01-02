// 《自己动手写编译器、链接器》配套源代码

#include "scc.h"
int syntax_state;
int syntax_level;
static int global_init_depth;
static void static_assert_declaration(void);

/* 未求值上下文（sizeof/_Alignof/typeof 的操作数）会正常走表达式解析与
 * 代码生成以确定类型，但其中产生的机器码和重定位必须丢弃。 */
typedef struct UnevalMark {
	int ind;
	int rel_off;
	int rsym;
} UnevalMark;

static void uneval_expr_begin(UnevalMark *m)
{
	m->ind = ind;
	m->rel_off = sec_rel ? sec_rel->data_offset : 0;
	m->rsym = rsym;
}

static void uneval_expr_end(const UnevalMark *m)
{
	ind = m->ind;
	if (sec_rel)
		sec_rel->data_offset = m->rel_off;
	rsym = m->rsym;
}

/***********************************************************
 * 功能:	解析翻译单位
 *
 * <translation_unit>::={external_declaration}<TK_EOF>
 **********************************************************/
int scc_pragma_pack;
static void scc_pack_marker(void)
{
	switch (token) {
	case KW_SCC_PACK_0: scc_pragma_pack = 0; break;
	case KW_SCC_PACK_1: scc_pragma_pack = 1; break;
	case KW_SCC_PACK_2: scc_pragma_pack = 2; break;
	case KW_SCC_PACK_4: scc_pragma_pack = 4; break;
	case KW_SCC_PACK_8: scc_pragma_pack = 8; break;
	case KW_SCC_PACK_16: scc_pragma_pack = 16; break;
	default: break;
	}
	get_token();
	if (token == TK_SEMICOLON)
		get_token();
}

void translation_unit()
{
	while(token != TK_EOF)
	{
		if (token >= KW_SCC_PACK_0 && token <= KW_SCC_PACK_16) {
			scc_pack_marker();
			continue;
		}
		external_declaration(SC_GLOBAL);
	}
}

/***********************************************************
 * 功能:	解析外部声明
 * l:		存储类型，局部的还是全局的
 *
 * <external_declaration>::=<function_definition>|<declaration>
 *
 * <function_definition>::= <type_specifier> <declarator><funcbody>
 *
 * <declaration>::= <type_specifier><TK_SEMICOLON>
 *		|<type_specifier>< init_declarator_list><TK_SEMICOLON>
 *
 * <init_declarator_list>::=
 *      <init_declarator>{<TK_COMMA> <init_declarator>}
 *
 * <init_declarator>::=
 *      <declarator>|<declarator> <TK_ASSIGN><initializer>
 *
 * 改写后文法：
 * <external_declaration>::=
 *  <type_specifier> (<TK_SEMICOLON> 
 *      |<declarator><funcbody>
 *	    |<declarator>[<TK_ASSIGN><initializer>]
 *	     {<TK_COMMA> <declarator>[<TK_ASSIGN><initializer>]}
 *		 <TK_SEMICOLON>
  **********************************************************/
static int init_slot_count(Type *t)
{
	int bt = t->t & T_BTYPE;
	if (bt == T_STRUCT)
	{
		int n = 0;
		Symbol *m = t->ref ? t->ref->next : NULL;
		for (; m; m = m->next)
			if (!m->init_skip)
				n += init_slot_count(&m->type);
		return n > 0 ? n : 1;
	}
	if (bt == T_UNION)
	{
		Symbol *m = t->ref ? t->ref->next : NULL;
		while (m && m->init_skip)
			m = m->next;
		return m ? init_slot_count(&m->type) : 1;
	}
	if ((t->t & T_ARRAY) && t->ref)
	{
		int n = t->ref->c > 0 ? t->ref->c : 1;
		int one = init_slot_count(&t->ref->type);
		return n * one;
	}
	return 1;
}

static int init_type_is_agg(Type *t);
static Symbol *init_find_member(Type *t, int name);

static long long infer_member_slot_offset(Type *t, Symbol *target)
{
	Symbol *m;
	long long off = 0;
	if (!t->ref)
		return 0;
	if (!(t->t & T_ARRAY) && (t->t & T_BTYPE) == T_UNION)
		return 0;
	for (m = t->ref->next; m; m = m->next)
	{
		int n;
		if (m->init_skip)
			continue;
		if (m == target)
			return off;
		n = init_slot_count(&m->type);
		off += n > 0 ? n : 1;
	}
	return off;
}

static int infer_slot_span(Type *t, long long rel, int *span)
{
	long long off = 0;
	int bt = t->t & T_BTYPE;
	*span = 1;
	if (t->t & T_ARRAY)
	{
		int n = t->ref ? t->ref->c : 0;
		int one = t->ref ? init_slot_count(&t->ref->type) : 1;
		long long idx, inside;
		if (one < 1)
			one = 1;
		if (n <= 0 || rel < 0 || rel >= (long long)n * one)
			return 1;
		idx = rel / one;
		inside = rel % one;
		(void)idx;
		if (inside == 0)
		{
			*span = one;
			return 1;
		}
		return infer_slot_span(&t->ref->type, inside, span);
	}
	if (bt == T_STRUCT)
	{
		Symbol *m;
		for (m = t->ref ? t->ref->next : NULL; m; m = m->next)
		{
			int ss;
			if (m->init_skip)
				continue;
			ss = init_slot_count(&m->type);
			if (ss < 1)
				ss = 1;
			if (rel == off)
			{
				*span = ss;
				return 1;
			}
			if (rel > off && rel < off + ss)
				return infer_slot_span(&m->type, rel - off, span);
			off += ss;
		}
		return 1;
	}
	if (bt == T_UNION)
	{
		Symbol *m = t->ref ? t->ref->next : NULL;
		while (m && m->init_skip)
			m = m->next;
		if (!m)
			return 1;
		if (rel == 0)
		{
			int ss = init_slot_count(&m->type);
			*span = ss > 0 ? ss : 1;
			return 1;
		}
		return infer_slot_span(&m->type, rel, span);
	}
	return 1;
}

static int infer_skip_expr(int i, int n)
{
	int par = 0, br = 0, brace = 0;
	while (i < n)
	{
		int c = tok_capture_code(i);
		if (c == TK_EOF)
			return i;
		if (par == 0 && br == 0 && brace == 0 && (c == TK_COMMA || c == TK_END))
			return i;
		if (c == TK_OPENPA)
			par++;
		else if (c == TK_CLOSEPA && par > 0)
			par--;
		else if (c == TK_OPENBR)
			br++;
		else if (c == TK_CLOSEBR && br > 0)
			br--;
		else if (c == TK_BEGIN)
			brace++;
		else if (c == TK_END && brace > 0)
			brace--;
		i++;
	}
	return i;
}


static int infer_paren_is_aggregate(int i, int n)
{
	int depth = 0;
	if (i >= n || tok_capture_code(i) != TK_OPENPA)
		return 0;
	while (i < n)
	{
		int c = tok_capture_code(i);
		if (c == TK_OPENPA)
			depth++;
		else if (c == TK_CLOSEPA)
		{
			depth--;
			if (depth == 0)
				return 0;
		}
		else if (c == KW_STRUCT || c == KW_UNION)
			return 1;
		else if (c >= TK_IDENT)
		{
			Symbol *sym = sym_search(c);
			if (sym && ((sym->type.t & T_BTYPE) == T_STRUCT ||
			            (sym->type.t & T_BTYPE) == T_UNION))
				return 1;
		}
		i++;
	}
	return 0;
}

static void make_unique_array_ref(Type *type)
{
	Symbol *an;
	Type elem;
	int r, c;
	if (!type || !(type->t & T_ARRAY) || !type->ref)
		return;
	elem = type->ref->type;
	r = type->ref->r;
	c = type->ref->c;
	an = sym_push(SC_ANOM, &elem, r, c);
	an->vla_dim = type->ref->vla_dim;
	type->ref = an;
}

static int str_unit_size_for_enc(int enc)
{
	return (enc == 2) ? 2 : ((enc == 1 || enc == 3) ? 4 : 1);
}

static Type str_elem_type_for_enc(int enc)
{
	Type t = int_type;
	t.ref = NULL;
	if (enc == 1) t.t = T_INT;
	else if (enc == 2) t.t = T_SHORT | T_QUNSIGNED;
	else if (enc == 3) t.t = T_INT | T_QUNSIGNED;
	else t.t = T_CHAR;
	return t;
}

static int str_total_units(void)
{
	int es = str_unit_size_for_enc(tkstr_enc);
	if (es == 1)
		return tkstr.count;
	return tkstr.count / es;
}

/* Evaluate simple integer constant expressions from captured tokens during
 * array-length inference (e.g. designator [10-3]). */
static int cap_binary_prec(int c)
{
	switch (c)
	{
	case TK_OR_OR: return 1;
	case TK_AND_AND: return 2;
	case TK_OR: return 3;
	case TK_XOR: return 4;
	case TK_AND: return 5;
	case TK_EQ: case TK_NEQ: return 6;
	case TK_LT: case TK_LEQ: case TK_GT: case TK_GEQ: return 7;
	case TK_SHL: case TK_SHR: return 8;
	case TK_PLUS: case TK_MINUS: return 9;
	case TK_STAR: case TK_DIVIDE: case TK_MOD: return 10;
	default: return 0;
	}
}

static long long cap_parse_expr(int *pos, int n, int min_prec, int *ok);

static long long cap_parse_primary(int *pos, int n, int *ok)
{
	int c, depth;
	long long v = 0;
	if (*pos >= n)
	{
		*ok = 0;
		return 0;
	}
	c = tok_capture_code(*pos);
	if (c == TK_OPENPA)
	{
		(*pos)++;
		v = cap_parse_expr(pos, n, 0, ok);
		depth = 0;
		while (*pos < n)
		{
			c = tok_capture_code(*pos);
			if (c == TK_OPENPA)
				depth++;
			else if (c == TK_CLOSEPA)
			{
				if (depth == 0)
				{
					(*pos)++;
					return v;
				}
				depth--;
			}
			(*pos)++;
		}
		*ok = 0;
		return 0;
	}
	if (c == TK_PLUS || c == TK_MINUS || c == TK_TILDE || c == TK_NOT)
	{
		(*pos)++;
		v = cap_parse_primary(pos, n, ok);
		if (c == TK_MINUS) return -v;
		if (c == TK_TILDE) return ~v;
		if (c == TK_NOT) return !v;
		return v;
	}
	if (c == TK_CINT || c == TK_CCHAR)
	{
		v = tok_capture_value(*pos);
		(*pos)++;
		return v;
	}
	if (c >= TK_IDENT)
	{
		Symbol *s = sym_search(c);
		(*pos)++;
		if (s && !(s->type.t & T_ARRAY) &&
		    (s->type.t & T_BTYPE) != T_FUNC)
			return s->c;
		*ok = 0;
		return 0;
	}
	*ok = 0;
	return 0;
}

static long long cap_parse_expr(int *pos, int n, int min_prec, int *ok)
{
	long long lhs = cap_parse_primary(pos, n, ok);
	while (*ok && *pos < n)
	{
		int c = tok_capture_code(*pos);
		int prec = cap_binary_prec(c);
		long long rhs;
		if (!prec || prec < min_prec)
			break;
		(*pos)++;
		rhs = cap_parse_expr(pos, n, prec + 1, ok);
		if (!*ok)
			break;
		switch (c)
		{
		case TK_PLUS: lhs += rhs; break;
		case TK_MINUS: lhs -= rhs; break;
		case TK_STAR: lhs *= rhs; break;
		case TK_DIVIDE:
			if (!rhs) { *ok = 0; return 0; }
			lhs /= rhs;
			break;
		case TK_MOD:
			if (!rhs) { *ok = 0; return 0; }
			lhs %= rhs;
			break;
		case TK_SHL: lhs <<= rhs; break;
		case TK_SHR: lhs >>= rhs; break;
		case TK_AND: lhs &= rhs; break;
		case TK_OR: lhs |= rhs; break;
		case TK_XOR: lhs ^= rhs; break;
		case TK_EQ: lhs = lhs == rhs; break;
		case TK_NEQ: lhs = lhs != rhs; break;
		case TK_LT: lhs = lhs < rhs; break;
		case TK_LEQ: lhs = lhs <= rhs; break;
		case TK_GT: lhs = lhs > rhs; break;
		case TK_GEQ: lhs = lhs >= rhs; break;
		case TK_AND_AND: lhs = lhs && rhs; break;
		case TK_OR_OR: lhs = lhs || rhs; break;
		default: break;
		}
	}
	return lhs;
}

static int infer_array_len(Type *type)
{
	int n, i, t;
	int depth = 0;
	int valid_init = 0;

	tok_capture_begin();
	if (token == TK_CSTR)
	{
		valid_init = 1;
		get_token();
	}
	else if (token == TK_BEGIN)
	{
		valid_init = 1;
		do
		{
			if (token == TK_BEGIN) depth++;
			else if (token == TK_END) depth--;
			get_token();
		} while (depth > 0);
	}
	else
	{
		while (token != TK_SEMICOLON && token != TK_COMMA && token != TK_EOF)
			get_token();
	}
	tok_capture_rewind();
	if (!valid_init)
		return -1;
	n = tok_capture_count();
	if (n <= 0)
		return 0;
	if (tok_capture_code(0) == TK_CSTR)
		return str_total_units();
	if (tok_capture_code(0) != TK_BEGIN || !type || !type->ref)
		return 0;
	{
		int S = init_slot_count(&type->ref->type);
		long long slot = 0, max_end = 0;
		if (S < 1)
			S = 1;
		i = 1;
		while (i < n)
		{
			t = tok_capture_code(i);
			if (t == TK_END || t == TK_EOF)
				break;
			{
				long long target = slot;
				long long consumed = 1;
				Type target_type = type->ref->type;
				int has_desig = 0;
				int is_range = 0;
				long long range_hi = -1;
				int j = i;
				if (t == TK_OPENBR || t == TK_DOT)
				{
					Type cur = *type;
					long long off = 0;
					has_desig = 1;
					while (j < n)
					{
						int c = tok_capture_code(j);
						if (c == TK_OPENBR)
						{
							long long ix = 0;
							int cok = 1;
							j++;
							ix = cap_parse_expr(&j, n, 0, &cok);
							if (!cok)
							{
								ix = 0;
								while (j < n && tok_capture_code(j) != TK_CLOSEBR &&
								       tok_capture_code(j) != TK_ELLIPSIS)
									j++;
							}
							if (j < n && tok_capture_code(j) == TK_ELLIPSIS)
							{
								long long ex = ix;
								j++;
								cok = 1;
								ex = cap_parse_expr(&j, n, 0, &cok);
								if (!cok)
									ex = ix;
								if (j < n && tok_capture_code(j) == TK_CLOSEBR)
									j++;
								if (j < n && tok_capture_code(j) == TK_ASSIGN)
									j++;
								is_range = 1;
								range_hi = ex;
								if (cur.t & T_ARRAY)
								{
									target_type = cur.ref->type;
									off = (long long)ix * init_slot_count(&target_type);
								}
								break;
							}
							if (j < n && tok_capture_code(j) == TK_CLOSEBR)
								j++;
							if (!(cur.t & T_ARRAY) || !cur.ref)
							{
								off = 0;
								break;
							}
							{
								Type elem = cur.ref->type;
								int es = init_slot_count(&elem);
								if (es < 1)
									es = 1;
								off += (long long)ix * es;
								cur = elem;
								target_type = elem;
							}
						}
						else if (c == TK_DOT)
						{
							int name;
							Symbol *m;
							j++;
							name = (j < n) ? tok_capture_code(j) : 0;
							if (j < n)
								j++;
							m = init_find_member(&cur, name);
							if (!m)
								break;
							off += infer_member_slot_offset(&cur, m);
							cur = m->type;
							target_type = m->type;
						}
						else
							break;
						if (j >= n)
							break;
						c = tok_capture_code(j);
						if (c != TK_OPENBR && c != TK_DOT)
							break;
					}
					i = j;
					if (i < n && tok_capture_code(i) == TK_ASSIGN)
						i++;
					target = off;
					if (is_range)
					{
						long long end = (range_hi + 1) * S;
						i = infer_skip_expr(i, n);
						if (end > max_end)
							max_end = end;
						slot = end;
						if (i < n && tok_capture_code(i) == TK_COMMA)
							i++;
						continue;
					}
				}
				{
					int nt = (i < n) ? tok_capture_code(i) : TK_EOF;
					if (has_desig)
					{
						long long ts = init_slot_count(&target_type);
						if (ts < 1)
							ts = 1;
						if (nt == TK_BEGIN)
							consumed = ts;
						else if (nt == TK_CSTR && (target_type.t & T_ARRAY))
							consumed = ts;
						else if (init_type_is_agg(&target_type) && nt == TK_OPENPA &&
						         infer_paren_is_aggregate(i, n))
							consumed = ts;
						else if (init_type_is_agg(&target_type) && nt >= TK_IDENT)
						{
							Symbol *s = sym_search(nt);
							if (s && init_type_is_agg(&s->type))
								consumed = ts;
						}
					}
					else
					{
						if (nt == TK_BEGIN)
						{
							if (slot % S == 0)
								consumed = S;
							else
							{
								int sp = 1;
								infer_slot_span(&type->ref->type, slot % S, &sp);
								consumed = sp;
							}
						}
						else if (nt == TK_CSTR && (type->ref->type.t & T_ARRAY))
						{
							if (slot % S == 0)
								consumed = S;
							else
							{
								int sp = 1;
								infer_slot_span(&type->ref->type, slot % S, &sp);
								consumed = sp;
							}
						}
						else if (init_type_is_agg(&type->ref->type) && nt == TK_OPENPA &&
						         slot % S == 0 && infer_paren_is_aggregate(i, n))
							consumed = S;
					}
					i = infer_skip_expr(i, n);
					{
						long long end = target + consumed;
						if (end > max_end)
							max_end = end;
						slot = end;
					}
				}
				if (i < n && tok_capture_code(i) == TK_COMMA)
					i++;
			}
		}
		return (int)((max_end + S - 1) / S);
	}
}

/* Return the trailing flexible array member of a struct type, if any. */
static Symbol *struct_flex_last_member(Type *type)
{
	Symbol *m, *last = NULL;
	if (!type || (type->t & T_BTYPE) != T_STRUCT || !type->ref)
		return NULL;
	for (m = type->ref->next; m; m = m->next)
		if (!m->init_skip)
			last = m;
	if (last && (last->type.t & T_ARRAY) && last->type.ref &&
	    last->type.ref->c < 0)
		return last;
	return NULL;
}

/* Find the subobject type and its flat slot span at a flat initializer slot. */
static int init_slot_target(Type *t, long long rel, Type *out, int *span)
{
	int bt = t->t & T_BTYPE;
	Symbol *m;
	*span = 1;
	if (t->t & T_ARRAY)
	{
		int one, count;
		if (!t->ref)
			return 0;
		one = init_slot_count(&t->ref->type);
		if (one < 1)
			one = 1;
		count = t->ref->c > 0 ? t->ref->c : 1;
		if (rel < 0 || rel >= (long long)count * one)
			return 0;
		if (rel == 0)
		{
			*out = *t;
			*span = count * one;
			return 1;
		}
		return init_slot_target(&t->ref->type, rel % one, out, span);
	}
	if (bt == T_STRUCT)
	{
		long long off = 0;
		for (m = t->ref ? t->ref->next : NULL; m; m = m->next)
		{
			int n;
			if (m->init_skip)
				continue;
			n = init_slot_count(&m->type);
			if (n < 1)
				n = 1;
			if (rel == off)
			{
				*out = m->type;
				*span = n;
				return 1;
			}
			if (rel > off && rel < off + n)
				return init_slot_target(&m->type, rel - off, out, span);
			off += n;
		}
		return 0;
	}
	if (bt == T_UNION)
	{
		for (m = t->ref ? t->ref->next : NULL; m; m = m->next)
			if (!m->init_skip)
				break;
		if (!m)
			return 0;
		if (rel == 0)
		{
			*out = m->type;
			*span = init_slot_count(&m->type);
			return 1;
		}
		return init_slot_target(&m->type, rel, out, span);
	}
	*out = *t;
	return 1;
}

/* Infer how many flexible-array elements a struct initializer supplies. */
static int infer_struct_flex_len(Type *type, int *out_count)
{
	Symbol *flex = struct_flex_last_member(type);
	Symbol *m;
	long long fixed_slots = 0, slot = 0, max_slot = 0;
	int elem_slots, depth = 0, valid = 0, n, i;
	if (!flex)
		return 0;
	for (m = type->ref->next; m && m != flex; m = m->next)
	{
		int ns;
		if (m->init_skip)
			continue;
		ns = init_slot_count(&m->type);
		fixed_slots += ns > 0 ? ns : 1;
	}
	elem_slots = init_slot_count(&flex->type.ref->type);
	if (elem_slots < 1)
		elem_slots = 1;
	tok_capture_begin();
	if (token == TK_BEGIN)
	{
		valid = 1;
		do
		{
			if (token == TK_BEGIN)
				depth++;
			else if (token == TK_END)
				depth--;
			get_token();
		} while (depth > 0 && token != TK_EOF);
	}
	else
	{
		while (token != TK_SEMICOLON && token != TK_COMMA &&
		       token != TK_EOF)
			get_token();
	}
	tok_capture_rewind();
	if (!valid)
		return 0;
	n = tok_capture_count();
	if (n <= 0 || tok_capture_code(0) != TK_BEGIN)
		return 0;
	i = 1;
	while (i < n)
	{
		int c = tok_capture_code(i);
		int end;
		if (c == TK_END || c == TK_EOF)
			break;
		if (c == TK_COMMA)
		{
			i++;
			continue;
		}
		end = infer_skip_expr(i, n);
		if (c == TK_DOT)
		{
			int j = i + 1;
			Symbol *dm = NULL;
			long long idx = 0;
			if (j < end && tok_capture_code(j) >= TK_IDENT)
			{
				dm = init_find_member(type, tok_capture_code(j));
				j++;
			}
			while (j < end && tok_capture_code(j) != TK_ASSIGN)
			{
				if (tok_capture_code(j) == TK_OPENBR &&
				    j + 1 < end && tok_capture_code(j + 1) == TK_CINT)
					idx = tok_capture_value(j + 1);
				j++;
			}
			if (j < end && tok_capture_code(j) == TK_ASSIGN)
				j++;
			if (dm == flex)
			{
				long long cnt = idx + 1;
				if (j < end && tok_capture_code(j) == TK_CSTR &&
				    elem_slots == 1)
				{
					int sc = tok_capture_strcount(j);
					cnt = idx + (sc > 0 ? sc : 1);
				}
				slot = fixed_slots + cnt * elem_slots;
			}
			else if (dm)
			{
				slot = infer_member_slot_offset(type, dm) + 1;
			}
		}
		else
		{
			int consumed = 1;
			if (slot >= fixed_slots)
			{
				if (c == TK_CSTR && elem_slots == 1)
				{
					int sc = tok_capture_strcount(i);
					consumed = sc > 0 ? sc : 1;
				}
				else if (c == TK_BEGIN)
					consumed = elem_slots;
			}
			else
			{
				Type tgt;
				int span = 1;
				if (init_slot_target(type, slot, &tgt, &span))
				{
					if (c == TK_BEGIN)
						consumed = span > 0 ? span : 1;
					else if (c == TK_CSTR && (tgt.t & T_ARRAY))
						consumed = span > 0 ? span : 1;
				}
			}
			slot += consumed;
		}
		if (slot > max_slot)
			max_slot = slot;
		i = end;
		if (i < n && tok_capture_code(i) == TK_COMMA)
			i++;
	}
	if (max_slot <= fixed_slots)
	{
		*out_count = 0;
		return 1;
	}
	*out_count = (int)((max_slot - fixed_slots + elem_slots - 1) /
	                   elem_slots);
	return 1;
}

/* Clone a struct type with a concrete flexible-array length for one object. */
static Type clone_struct_with_flex_len(Type *type, int count)
{
	Type out = *type;
	Symbol *src = type->ref;
	Symbol *head = (Symbol *)mallocz(sizeof(Symbol));
	Symbol *tail = head;
	Symbol *m;
	int align, orig_size, elem_align, elem_size;
	if (!src)
		return out;
	head->v = src->v;
	head->r = src->r;
	head->c = src->c;
	for (m = src->next; m; m = m->next)
	{
		Symbol *copy = (Symbol *)mallocz(sizeof(Symbol));
		*copy = *m;
		copy->next = NULL;
		if (m == struct_flex_last_member(type) && m->type.ref)
		{
			Symbol *aref = (Symbol *)mallocz(sizeof(Symbol));
			*aref = *m->type.ref;
			aref->c = count;
			aref->next = NULL;
			aref->prev_tok = NULL;
			copy->type.ref = aref;
		}
		tail->next = copy;
		tail = copy;
	}
	orig_size = type_size(type, &align);
	head->c = src->c;
	head->flex_extra = 0;
	m = struct_flex_last_member(type);
	if (m && m->type.ref)
	{
		elem_size = type_size(&m->type.ref->type, &elem_align);
		if (m->c + count * elem_size > orig_size)
			head->flex_extra = m->c + count * elem_size - orig_size;
	}
	out.ref = head;
	return out;
}

static int token_is_typedef(int v);

static int function_has_oldstyle_params(Type *ft)
{
	Symbol *s;
	if ((ft->t & T_BTYPE) != T_FUNC || !ft->ref)
		return 0;
	for (s = ft->ref->next; s; s = s->next)
		if (s->old_style)
			return 1;
	return 0;
}

/* Parse the K&R parameter declaration list between the identifier list and
 * the function body, e.g.  float fx(x) float x; { ... }.
 * Tags declared in this list have prototype/function scope only, so the
 * token struct-table entries are restored after the list is consumed. */
static void parse_oldstyle_param_declarations(Type *ft)
{
	int old_count = tktable.count;
	int i;
	Symbol **saved = NULL;
	if (old_count > 0)
	{
		saved = (Symbol **)malloc(sizeof(Symbol *) * old_count);
		if (!saved)
			error("内存分配失败");
		for (i = 0; i < old_count; i++)
			saved[i] = ((TkWord *)tktable.data[i])->sym_struct;
	}
	while (token != TK_BEGIN && token != TK_SEMICOLON && token != TK_EOF)
	{
		Type btype, pt;
		int name;
		while (token == KW_REGISTER || token == KW_AUTO ||
		       token == KW_CONST || token == KW_VOLATILE ||
		       token == KW_RESTRICT)
		{
			syntax_state = SNTX_SP;
			get_token();
		}
		if (!type_specifier(&btype))
			error("无效类型标识符");
		while (1)
		{
			Symbol *ps;
			pt = btype;
			name = 0;
			declarator(&pt, &name, NULL);
			if (pt.t & T_ARRAY)
				pt.t &= ~T_ARRAY;
			if ((pt.t & T_BTYPE) == T_FUNC)
				mk_pointer(&pt);
			for (ps = ft->ref ? ft->ref->next : NULL; ps; ps = ps->next)
			{
				if ((ps->v & ~SC_PARAMS) == name)
				{
					ps->type = pt;
					/* K&R float parameters are passed using the default
					 * argument promotion (double) but behave as float
					 * inside the function body. */
					ps->old_style = ((pt.t & T_BTYPE) == T_FLOAT) ? 2 : 0;
					break;
				}
			}
			if (token == TK_COMMA)
			{
				get_token();
				continue;
			}
			break;
		}
		skip(TK_SEMICOLON);
	}
	/* Restore file-scope tag visibility. */
	for (i = 0; i < tktable.count; i++)
	{
		TkWord *tw = (TkWord *)tktable.data[i];
		tw->sym_struct = (i < old_count) ? saved[i] : NULL;
	}
	if (saved)
		free(saved);
}

void external_declaration(int l)
{
	Type btype, type;
	int v, has_init, r, addr;
	int is_typedef = 0, is_extern = 0, is_static = 0;
	int decl_qual = 0, saw_decl_spec = 0;
	Symbol *sym, *existing;
	Section *sec = NULL;

	if (token == KW_STATIC_ASSERT)
	{
		static_assert_declaration();
		return;
	}

	while (token == KW_TYPEDEF || token == KW_STATIC || token == KW_EXTERN ||
	       token == KW_AUTO || token == KW_REGISTER || token == KW_INLINE ||
	       token == KW_NORETURN || token == KW_THREAD_LOCAL || token == KW_ATOMIC ||
	       token == KW_CONST || token == KW_VOLATILE || token == KW_RESTRICT)
	{
		if (token == KW_TYPEDEF) is_typedef = 1;
		else if (token == KW_EXTERN) is_extern = 1;
		else if (token == KW_STATIC) is_static = 1;
		else if (token == KW_CONST) decl_qual |= T_QCONST;
		else if (token == KW_VOLATILE) decl_qual |= T_QVOLATILE;
		else if (token == KW_RESTRICT) decl_qual |= T_QRESTRICT;
		saw_decl_spec = 1;
		syntax_state = SNTX_SP;
		get_token();
	}

	if (!type_specifier(&btype)) 
	{
		/* C89 隐式 int：const x; / auto **p; 等仅带限定符或存储类的声明。 */
		if ((saw_decl_spec &&
		     (token >= TK_IDENT || token == TK_STAR || token == TK_OPENPA)) ||
		    (token >= TK_IDENT && !token_is_typedef(token)))
		{
			btype = int_type;
		}
		else
		{
			expect("<类型区分符>");
		}
	}
	btype.t |= decl_qual;
	
	if (token == TK_SEMICOLON)
	{
		get_token();
		return;
	}
	while (1) 
	{
		type = btype;
		declarator (&type, &v, NULL);

		if ((type.t & T_BTYPE) == T_FUNC &&
		    function_has_oldstyle_params(&type) &&
		    token != TK_BEGIN && token != TK_SEMICOLON &&
		    token != TK_COMMA)
			parse_oldstyle_param_declarations(&type);

		if (token == TK_BEGIN) //函数定义
		{
			if (l == SC_LOCAL)
				error("不支持函数嵌套定义");
			if ((type.t & T_BTYPE) != T_FUNC)
				expect("<函数定义>");	
			sym = sym_search(v);
			if (sym)	
			{
				if ((sym->type.t & T_BTYPE) != T_FUNC)
					error("'%s'重定义", get_tkstr(v));
				/* If an explicit prototype with a float parameter was visible
				 * before this K&R definition, calls made through the prototype
				 * pass float in the ABI instead of the default-promoted double. */
				if (sym->type.ref && type.ref)
				{
					Symbol *op = sym->type.ref->next;
					Symbol *np = type.ref->next;
					while (op && np)
					{
						if (np->old_style == 2 && op->old_style == 0 &&
						    (op->type.t & T_BTYPE) == T_FLOAT)
							np->old_style = 0;
						op = op->next;
						np = np->next;
					}
				}
				sym->type = type;
			}
			else
				sym = func_sym_push(v, &type);
			sym->r = SC_SYM | SC_GLOBAL;
			funcbody(sym, is_static);
			break;
		}
		else
		{
			if (is_typedef)
			{
				sym_push(v, &type, SC_TYPEDEF, 0);
			}
			else if ((type.t & T_BTYPE) == T_FUNC)
			{
				existing = sym_search(v);
				if (existing == NULL ||
				    ((existing->type.t & T_BTYPE) != T_FUNC &&
				     (existing->r & SC_VALMASK) == SC_LOCAL))
					sym_push(v, &type, SC_GLOBAL | SC_SYM, 0);
				else if ((existing->type.t & T_BTYPE) == T_FUNC)
					existing->type = type;
				else
					sym_push(v, &type, SC_GLOBAL | SC_SYM, 0);
			}
			else if (is_extern)
			{
				existing = sym_search(v);
				if (l == SC_LOCAL)
				{
					Symbol *gs = existing;
					while (gs && (gs->r & SC_VALMASK) != SC_GLOBAL)
						gs = gs->prev_tok;
					if (gs)
					{
						/* 块作用域 extern 声明隐藏同名局部变量，引用全局对象 */
						sym_push(v, &gs->type, gs->r, gs->c);
					}
					else
					{
						int er = SC_GLOBAL | SC_SYM;
						if (!(type.t & T_ARRAY))
							er |= SC_LVAL;
						sym = sym_push(v, &type, er, 0);
						sym->is_undef = 1;
						coffsym_add_update(sym, 0, IMAGE_SYM_UNDEFINED, 0, IMAGE_SYM_CLASS_EXTERNAL);
					}
				}
				else if (existing == NULL)
				{
					int er = SC_GLOBAL | SC_SYM;
					if (!(type.t & T_ARRAY))
						er |= SC_LVAL;
					sym = sym_push(v, &type, er, 0);
					sym->is_undef = 1;
					coffsym_add_update(sym, 0, IMAGE_SYM_UNDEFINED, 0, IMAGE_SYM_CLASS_EXTERNAL);
				}
			}
			else
			{
				r=0;
				if (!(type.t & T_ARRAY))
					r |= SC_LVAL;
				r |= l;
				if (l == SC_LOCAL && is_static)
					;
				has_init = (token == TK_ASSIGN);
				if(has_init)
				{
					get_token();
					if ((type.t & T_ARRAY) && type.ref && type.ref->c < 0)
					{
						int inferred;
						make_unique_array_ref(&type);
						inferred = infer_array_len(&type);
						if (inferred >= 0)
							type.ref->c = inferred;
					}
					else if ((type.t & T_BTYPE) == T_STRUCT &&
					         struct_flex_last_member(&type))
					{
						int flex_count;
						if (infer_struct_flex_len(&type, &flex_count) &&
						    flex_count > 0)
							type = clone_struct_with_flex_len(&type, flex_count);
					}
				}

				if (l == SC_LOCAL && is_static)
				{
					static int static_local_seq = 0;
					char uniq[160];
					int uv, gr, gaddr;
					Section *gsec;
					Symbol *gsym, *alias;
					const char *nm = ((TkWord *)tktable.data[v])->spelling;
					sprintf(uniq, "__static_%d_%s", ++static_local_seq, nm);
					uv = tkword_insert(uniq)->tkcode;
					gr = SC_GLOBAL;
					if (!(type.t & T_ARRAY))
						gr |= SC_LVAL;
					gsec = allocate_storage(&type, gr, has_init, uv, &gaddr);
					gsym = var_sym_put(&type, gr, uv, gaddr);
					if (gsym)
					{
						coffsym_add_update(gsym, gaddr, gsec->index, 0, IMAGE_SYM_CLASS_EXTERNAL);
						if (has_init)
							initializer(&type, gaddr, gsec);
					}
					alias = sym_push(v, &type, (gr | SC_SYM), 0);
					if (alias && gsym)
						alias->c = gsym->c;
				}
				else if ((existing = (l == SC_GLOBAL) ? sym_search(v) : NULL) &&
				         ((existing->r & SC_VALMASK) != SC_TYPEDEF) &&
				         ((existing->type.t & T_BTYPE) != T_FUNC))
				{
					if (has_init || existing->is_undef)
					{
						short sclass = IMAGE_SYM_CLASS_EXTERNAL;
#if defined(SCC_TARGET_ELF)
						if (is_static)
							sclass = IMAGE_SYM_CLASS_STATIC;
						else if (!has_init)
							sclass = IMAGE_SYM_CLASS_WEAK_EXTERNAL;
#endif
						sec = allocate_storage(&type, r, has_init, v, &addr);
						existing->type = type;
						existing->r = r | SC_SYM;
						existing->is_undef = 0;
						coffsym_add_update(existing, addr, sec->index, 0, sclass);
						if (has_init)
							initializer(&type, addr, sec);
					}
				}
				else
				{
					sec = allocate_storage(&type, r, has_init, v, &addr); 
					sym = var_sym_put(&type, r, v, addr);
					if (l == SC_GLOBAL)
					{
						short sclass = IMAGE_SYM_CLASS_EXTERNAL;
#if defined(SCC_TARGET_ELF)
						if (is_static)
							sclass = IMAGE_SYM_CLASS_STATIC;
						else if (!has_init)
							sclass = IMAGE_SYM_CLASS_WEAK_EXTERNAL;
#endif
						coffsym_add_update(sym, addr, sec->index, 0, sclass);
					}
					if (has_init)
						initializer(&type, addr, sec);
				}
			}
		    if (token == TK_COMMA) 
			{
				get_token();
			}
			else
			{
			  syntax_state = SNTX_LF_HT;
			  skip(TK_SEMICOLON);
			  break;
			}			
		}
	}	
}

/*********************************************************** 
 * 功能:	解析初值符
 * type:	变量类型
 * c:		变量相关值
 * sec:		变量所在节
 *
 * < initializer>::=<assignment_expression>
 **********************************************************/
static void initializer_rec(Type *type, int c, Section *sec);
static void initializer_string(Type *type, int c, Section *sec);
int scc_init_bit_width, scc_init_bit_offset;
static int try_const_expr(long long *out);
static void init_bits_from_symbol(Symbol *m)
{
	if (m && m->bit_width > 0)
	{
		scc_init_bit_width = m->bit_width;
		scc_init_bit_offset = m->bit_offset;
	}
	else
	{
		scc_init_bit_width = 0;
		scc_init_bit_offset = 0;
	}
}
static int try_cf_const_expr(Type *target, long long *out);
static int decl_peek_next_token(void);
/* Copy a global aggregate produced by a compound literal (or parenthesized
 * expression) into a global initializer target, including data relocations. */
static void initializer_copy_global(Type *type, int c, Section *sec)
{
	Section *src = NULL;
	int size, align, src_off, old_bytes, nrel, i;
	Operand *op = optop;

	if (!sec)
		return;
	if ((op->r & (SC_VALMASK | SC_LVAL)) != (SC_GLOBAL | SC_LVAL) ||
	    !(op->r & SC_SYM))
		error("全局变量必须用常量初始化");
	if (op->sym == sym_sec_data)
		src = sec_data;
	else if (op->sym == sym_sec_rdata)
		src = sec_rdata;
	else
		error("全局变量必须用常量初始化");
	src_off = (int)op->value;
	size = type_size(type, &align);
	if (size < 0)
		size = 0;
	if (size > 0 && src && src_off >= 0 && src_off + size <= src->data_offset)
		memcpy(sec->data + c, src->data + src_off, size);
	if (sec_rel && sec_rel->data_offset > 0 && size > 0 && src)
	{
		old_bytes = sec_rel->data_offset;
		nrel = old_bytes / (int)sizeof(CoffReloc);
		if (nrel > 0)
		{
			CoffReloc *snap = (CoffReloc *)malloc(old_bytes);
			memcpy(snap, sec_rel->data, old_bytes);
			for (i = 0; i < nrel; i++)
			{
				int roff = (int)snap[i].offset;
				if ((int)snap[i].section == (int)src->index &&
				    roff >= src_off && roff < src_off + size)
				{
					CoffReloc *nr = (CoffReloc *)section_ptr_add(sec_rel, sizeof(CoffReloc));
					*nr = snap[i];
					nr->offset = (DWORD)(c + (roff - src_off));
				}
			}
			free(snap);
		}
	}
	operand_pop();
}

static void initializer_anon_group(Symbol *first, int c, Section *sec);
static int initializer_is_flat_aggregate(Type *type);

#define INIT_MAX_DEPTH 24

typedef struct
{
	Symbol *sym;		/* struct/union member, NULL for array element */
	int index;		/* array element index */
	Type type;		/* selected subobject type */
	int off;		/* absolute byte offset from enclosing object base */
} InitStep;

typedef struct
{
	Type root;
	int base;
	Section *sec;
	InitStep steps[INIT_MAX_DEPTH];
	int depth;
	int done;
} InitCursor;

static int init_type_is_agg(Type *t)
{
	int bt;
	if (t->t & T_ARRAY)
		return t->ref != NULL;
	bt = t->t & T_BTYPE;
	return bt == T_STRUCT || bt == T_UNION;
}

static void init_make_array_step(Type *parent, int parent_off, int idx, InitStep *s)
{
	int esize, ealign;
	Type elem = parent->ref->type;
	esize = type_size(&elem, &ealign);
	s->sym = NULL;
	s->index = idx;
	s->type = elem;
	s->off = parent_off + idx * esize;
}

static void init_make_member_step(int parent_off, Symbol *m, InitStep *s)
{
	s->sym = m;
	s->index = 0;
	s->type = m->type;
	s->off = parent_off + m->c;
}

static Symbol *init_first_member(Type *agg)
{
	Symbol *m = agg->ref ? agg->ref->next : NULL;
	while (m && m->init_skip)
		m = m->next;
	return m;
}

static Symbol *init_next_member(Type *agg, Symbol *cur)
{
	Symbol *m = cur ? cur->next : NULL;
	while (m && m->init_skip)
		m = m->next;
	return m;
}

static int init_first_child_step(Type *parent, int parent_off, InitStep *s)
{
	if (parent->t & T_ARRAY)
	{
		if (!parent->ref || parent->ref->c <= 0)
			return 0;
		init_make_array_step(parent, parent_off, 0, s);
		return 1;
	}
	if ((parent->t & T_BTYPE) == T_STRUCT || (parent->t & T_BTYPE) == T_UNION)
	{
		Symbol *m = init_first_member(parent);
		if (!m)
			return 0;
		init_make_member_step(parent_off, m, s);
		return 1;
	}
	return 0;
}

static int init_next_child_step(Type *parent, int parent_off, InitStep *cur, InitStep *s)
{
	if (parent->t & T_ARRAY)
	{
		int idx = cur->index + 1;
		if (!parent->ref || idx < 0 || idx >= parent->ref->c)
			return 0;
		init_make_array_step(parent, parent_off, idx, s);
		return 1;
	}
	if ((parent->t & T_BTYPE) == T_UNION)
		return 0;
	if ((parent->t & T_BTYPE) == T_STRUCT)
	{
		Symbol *m = init_next_member(parent, cur->sym);
		if (!m)
			return 0;
		init_make_member_step(parent_off, m, s);
		return 1;
	}
	return 0;
}

static void init_cursor_descend(InitCursor *cur)
{
	while (cur->depth > 0 && cur->depth < INIT_MAX_DEPTH)
	{
		Type *pt = &cur->steps[cur->depth - 1].type;
		int poff = cur->steps[cur->depth - 1].off;
		InitStep next;
		if (!init_type_is_agg(pt))
			break;
		if (!init_first_child_step(pt, poff, &next))
			break;
		cur->steps[cur->depth++] = next;
	}
}

static void init_cursor_begin(InitCursor *cur)
{
	InitStep first;
	cur->depth = 0;
	cur->done = 0;
	if (init_first_child_step(&cur->root, cur->base, &first))
	{
		cur->steps[0] = first;
		cur->depth = 1;
		init_cursor_descend(cur);
	}
	else
		cur->done = 1;
}

static int init_step_is_first_child(Type *parent, InitStep *s)
{
	if (parent->t & T_ARRAY)
		return s->index == 0;
	if ((parent->t & T_BTYPE) == T_STRUCT || (parent->t & T_BTYPE) == T_UNION)
		return s->sym && s->sym == init_first_member(parent);
	return 0;
}

static int init_cursor_choose(InitCursor *cur)
{
	int L, j;
	for (L = 0; L < cur->depth; L++)
	{
		if (!init_type_is_agg(&cur->steps[L].type))
			continue;
		for (j = L + 1; j < cur->depth; j++)
			if (!init_step_is_first_child(&cur->steps[j - 1].type, &cur->steps[j]))
				break;
		if (j == cur->depth)
			return L;
	}
	return -1;
}

static void init_cursor_advance_level(InitCursor *cur, int L)
{
	if (cur->done)
		return;
	cur->depth = L + 1;
	while (cur->depth > 0)
	{
		int idx = cur->depth - 1;
		Type *parent;
		int poff;
		InitStep next;
		if (idx == 0)
		{
			parent = &cur->root;
			poff = cur->base;
		}
		else
		{
			parent = &cur->steps[idx - 1].type;
			poff = cur->steps[idx - 1].off;
		}
		if (!(parent->t & T_ARRAY) && (parent->t & T_BTYPE) == T_UNION)
		{
			cur->depth--;
			continue;
		}
		if (init_next_child_step(parent, poff, &cur->steps[idx], &next))
		{
			cur->steps[idx] = next;
			cur->depth = idx + 1;
			init_cursor_descend(cur);
			return;
		}
		cur->depth--;
	}
	cur->done = 1;
}

static int init_designator_index(void)
{
	int ix = 0;
	long long cv;
	if (try_const_expr(&cv))
		return (int)cv;
	if (token == TK_CINT)
	{
		ix = tkvalue;
		get_token();
	}
	else if (token >= TK_IDENT)
	{
		Symbol *s = sym_search(token);
		ix = s ? s->c : 0;
		get_token();
	}
	return ix;
}

static Symbol *init_find_member(Type *t, int name)
{
	Symbol *m;
	if ((t->t & T_ARRAY) || !t->ref)
		return NULL;
	if ((t->t & T_BTYPE) != T_STRUCT && (t->t & T_BTYPE) != T_UNION)
		return NULL;
	for (m = t->ref->next; m; m = m->next)
		if ((m->v & ~SC_MEMBER) == name)
			return m;
	return NULL;
}

static int init_is_first_anon_member(Type *parent, Symbol *sym)
{
	Symbol *m;
	if (!sym || !sym->anon_group)
		return 0;
	for (m = parent->ref ? parent->ref->next : NULL; m; m = m->next)
	{
		if (m == sym)
			return 1;
		if (!m->init_skip && m->anon_group == sym->anon_group)
			return 0;
	}
	return 1;
}

static void init_discard_initializer(void)
{
	if (token == TK_BEGIN)
	{
		int depth = 0;
		do
		{
			if (token == TK_BEGIN)
				depth++;
			else if (token == TK_END)
				depth--;
			get_token();
		} while (depth > 0 && token != TK_EOF);
	}
	else
	{
		assignment_expression();
		operand_pop();
	}
}

/* Parse a braced aggregate initializer with full C99 designator chains and
 * sequential continuation after designated subobjects. */
static void initializer_aggregate_braced(Type *root, int base, Section *sec)
{
	InitCursor cur;
	InitStep dsteps[INIT_MAX_DEPTH];
	int ddepth;
	int root_is_array = (root->t & T_ARRAY) != 0;

	cur.root = *root;
	cur.base = base;
	cur.sec = sec;
	init_cursor_begin(&cur);
	get_token(); /* '{' */
	while (token != TK_END && token != TK_EOF)
	{
		if (token == TK_DOT || token == TK_OPENBR)
		{
			Type ctype = *root;
			int coff = base;
			int bad = 0;
			int range_done = 0;
			Symbol *last_dm = NULL;
			ddepth = 0;
			while (token == TK_DOT || token == TK_OPENBR)
			{
				if (token == TK_DOT)
				{
					int name;
					Symbol *m;
					if ((ctype.t & T_ARRAY) ||
					    ((ctype.t & T_BTYPE) != T_STRUCT && (ctype.t & T_BTYPE) != T_UNION))
						error("成员指示符只能用于结构体或联合体");
					get_token();
					name = token;
					if (name < TK_IDENT)
						expect("成员变量名");
					get_token();
					m = init_find_member(&ctype, name);
					if (!m)
						error("没有此成员变量: %s", get_tkstr(name));
					last_dm = m;
					if (ddepth < INIT_MAX_DEPTH)
						init_make_member_step(coff, m, &dsteps[ddepth]);
					ddepth++;
					coff += m->c;
					ctype = m->type;
				}
				else
				{
					int ix, ex;
					int count;
					Type elem;
					int esize, ealign;
					get_token(); /* '[' */
					ix = init_designator_index();
					if (token == TK_ELLIPSIS)
					{
						get_token();
						ex = init_designator_index();
						skip(TK_CLOSEBR);
						if (ddepth != 0 || !root_is_array)
							error("数组范围指示符只能用于顶层数组初始化");
						if (token == TK_ASSIGN)
							get_token();
						count = root->ref ? root->ref->c : 0;
						if (ix >= 0 && ix < count && ex >= ix)
						{
							int first = ix;
							int last = ex;
							int j;
							if (last >= count)
								last = count - 1;
							elem = root->ref->type;
							esize = type_size(&elem, &ealign);
							if (sec)
							{
								/* Static/global range initializer: parse the first
								 * element once, then copy both initialized bytes and
								 * data relocations to every remaining element.  Supports
								 * braced aggregates, strings and compound literals. */
								int first_off = base + first * esize;
								initializer_rec(&elem, first_off, sec);
								if (esize > 0)
								{
									int old_bytes = sec_rel ? sec_rel->data_offset : 0;
									int nrel = old_bytes / (int)sizeof(CoffReloc);
									CoffReloc *snap = NULL;
									if (nrel > 0)
									{
										snap = (CoffReloc *)malloc(old_bytes);
										memcpy(snap, sec_rel->data, old_bytes);
									}
									for (j = first + 1; j <= last; j++)
									{
										int dst = base + j * esize;
										memcpy(sec->data + dst, sec->data + first_off, esize);
										if (snap)
										{
											int k;
											for (k = 0; k < nrel; k++)
											{
												int roff = (int)snap[k].offset;
												if ((int)snap[k].section == (int)sec->index &&
												    roff >= first_off && roff < first_off + esize)
												{
													CoffReloc *nr = (CoffReloc *)section_ptr_add(sec_rel, sizeof(CoffReloc));
													*nr = snap[k];
													nr->offset = (DWORD)(dst + (roff - first_off));
												}
											}
										}
									}
									if (snap)
										free(snap);
								}
							}
							else
							{
								int keep;
								void *snap;
								tok_capture_begin();
								initializer_rec(&elem, base + first * esize, sec);
								tok_capture_stop();
								keep = tok_capture_count() - 1;
								snap = tok_capture_save(keep);
								for (j = first + 1; j <= last; j++)
								{
									tok_snap_replay_tail(snap);
									initializer_rec(&elem, base + j * esize, sec);
								}
								tok_snap_free(snap);
							}
							{
								InitStep last_step;
								init_make_array_step(root, base, last, &last_step);
								cur.steps[0] = last_step;
								cur.depth = 1;
								cur.done = 0;
								init_cursor_advance_level(&cur, 0);
							}
						}
						else
							init_discard_initializer();
						range_done = 1;
						break;
					}
					skip(TK_CLOSEBR);
					if (!(ctype.t & T_ARRAY) || !ctype.ref)
						error("数组下标指示符只能用于数组");
					count = ctype.ref->c;
					if (ix < 0 || ix >= count)
						bad = 1;
					elem = ctype.ref->type;
					esize = type_size(&elem, &ealign);
					if (ddepth < INIT_MAX_DEPTH)
						init_make_array_step(&ctype, coff, ix, &dsteps[ddepth]);
					ddepth++;
					coff += ix * esize;
					ctype = elem;
				}
			}
			if (range_done)
			{
			}
			else
			{
				if (token == TK_ASSIGN)
					get_token();
				if (bad || ddepth <= 0 || ddepth > INIT_MAX_DEPTH)
					init_discard_initializer();
				else
				{
					init_bits_from_symbol(last_dm);
					initializer_rec(&ctype, coff, sec);
					init_bits_from_symbol(NULL);
					memcpy(cur.steps, dsteps, ddepth * sizeof(InitStep));
					cur.depth = ddepth;
					cur.done = 0;
					init_cursor_advance_level(&cur, ddepth - 1);
				}
			}
		}
		else if (cur.done)
		{
			init_discard_initializer();
		}
		else
		{
			int Lsh = init_cursor_choose(&cur);
			int L = cur.depth - 1;
			InitStep chosen;
			Type parent;
			int pbase;
			int handled_group = 0;
			if (Lsh >= 0)
			{
				Type *st = &cur.steps[Lsh].type;
				if (token == TK_BEGIN)
					L = Lsh;
				else if (token == TK_CSTR)
				{
					int j, found = -1;
					for (j = Lsh; j < cur.depth; j++)
						if (cur.steps[j].type.t & T_ARRAY)
							found = j;
					L = found >= 0 ? found : Lsh;
				}
				else
				{
					int bt = st->t & T_BTYPE;
					if (!(st->t & T_ARRAY) && (bt == T_STRUCT || bt == T_UNION) &&
					    !initializer_is_flat_aggregate(st))
						L = Lsh;
					else
						L = cur.depth - 1;
				}
			}
			chosen = cur.steps[L];
			parent = (L == 0) ? cur.root : cur.steps[L - 1].type;
			pbase = (L == 0) ? cur.base : cur.steps[L - 1].off;
			if (token == TK_BEGIN && chosen.sym && chosen.sym->anon_group &&
			    init_is_first_anon_member(&parent, chosen.sym))
			{
				int gid = chosen.sym->anon_group;
				initializer_anon_group(chosen.sym, pbase, sec);
				init_cursor_advance_level(&cur, L);
				while (!cur.done && cur.depth > L && cur.steps[L].sym &&
				       cur.steps[L].sym->anon_group == gid)
					init_cursor_advance_level(&cur, L);
				handled_group = 1;
			}
			if (!handled_group)
			{
				init_bits_from_symbol(chosen.sym);
				initializer_rec(&chosen.type, chosen.off, sec);
				init_bits_from_symbol(NULL);
				init_cursor_advance_level(&cur, L);
			}
		}
		if (token == TK_COMMA)
		{
			get_token();
			if (token == TK_END)
				break;
		}
		else
			break;
	}
	skip(TK_END);
}

static void initializer_array(Type *type, int c, Section *sec)
{
	initializer_aggregate_braced(type, c, sec);
}

static void initializer_flat(Type *type, int c, Section *sec);

static void initializer_flat(Type *type, int c, Section *sec)
{
	int bt = type->t & T_BTYPE;
	if (type->t & T_ARRAY)
	{
		Type elem = type->ref->type;
		int esize, ealign, cnt, i;
		if (token == TK_CSTR)
		{
			initializer_string(type, c, sec);
			return;
		}
		cnt = type->ref->c;
		type_size(&elem, &ealign);
		esize = type_size(&elem, &ealign);
		for (i = 0; i < cnt; i++)
		{
			if (token == TK_OPENBR || token == TK_DOT)
				break;
			if (i > 0)
			{
				if (token == TK_COMMA)
				{
					int nxt = decl_peek_next_token();
					if (nxt == TK_OPENBR || nxt == TK_DOT)
						break;
					get_token();
					if (token == TK_END || token == TK_CLOSEBR)
						break;
				}
				else
					break;
			}
			if (token == TK_END || token == TK_CLOSEBR ||
			    token == TK_OPENBR || token == TK_DOT)
				break;
			initializer_flat(&elem, c + i * esize, sec);
		}
	}
	else if (bt == T_STRUCT || bt == T_UNION)
	{
		Symbol *mem = type->ref ? type->ref->next : NULL;
		while (mem)
		{
			if (mem->init_skip) { mem = mem->next; continue; }
			if (token == TK_OPENBR || token == TK_DOT)
				break;
			init_bits_from_symbol(mem);
			initializer_flat(&mem->type, c + mem->c, sec);
			init_bits_from_symbol(NULL);
			if (bt == T_UNION)
				break;
			mem = mem->next;
			if (mem)
			{
				if (token == TK_COMMA)
				{
					int nxt = decl_peek_next_token();
					if (nxt == TK_OPENBR || nxt == TK_DOT)
						break;
					get_token();
				}
				else
					break;
			}
		}
	}
	else
	{
		initializer_rec(type, c, sec);
	}
}

static void initializer_anon_group(Symbol *first, int c, Section *sec)
{
	int gid = first->anon_group;
	int base = first->c;
	Symbol *head = (Symbol *)mallocz(sizeof(Symbol));
	Symbol *tail = head;
	Symbol *m, *copy;
	Type ft;

	for (m = first; m != NULL && m->anon_group == gid; m = m->next)
	{
		copy = (Symbol *)mallocz(sizeof(Symbol));
		copy->v = m->v;
		copy->type = m->type;
		copy->c = m->c - base;
		copy->init_skip = m->init_skip;
		copy->bit_width = m->bit_width;
		copy->bit_offset = m->bit_offset;
		tail->next = copy;
		tail = copy;
	}
	ft.t = first->anon_group_union ? T_UNION : T_STRUCT;
	ft.ref = head;
	initializer_rec(&ft, c + base, sec);
	while (head)
	{
		m = head->next;
		free(head);
		head = m;
	}
}

static void initializer_struct(Type *type, int c, Section *sec)
{
	initializer_aggregate_braced(type, c, sec);
}

static int utf8_decode_all(const unsigned char *u, int len, int *out, int max)
{
	int j = 0, k = 0;
	while (j < len && u[j])
	{
		int cp;
		if (u[j] < 0x80) { cp = u[j]; j += 1; }
		else if ((u[j] & 0xE0) == 0xC0 && j + 1 < len)
		{ cp = ((u[j] & 0x1F) << 6) | (u[j+1] & 0x3F); j += 2; }
		else if ((u[j] & 0xF0) == 0xE0 && j + 2 < len)
		{ cp = ((u[j] & 0x0F) << 12) | ((u[j+1] & 0x3F) << 6) | (u[j+2] & 0x3F); j += 3; }
		else if ((u[j] & 0xF8) == 0xF0 && j + 3 < len)
		{ cp = ((u[j] & 0x07) << 18) | ((u[j+1] & 0x3F) << 12) | ((u[j+2] & 0x3F) << 6) | (u[j+3] & 0x3F); j += 4; }
		else { cp = u[j]; j += 1; }
		if (k < max)
			out[k] = cp;
		k++;
	}
	return k;
}

static void initializer_string(Type *type, int c, Section *sec)
{
	int size, align, n;
	type_size(type, &align);
	size = type_size(type, &align);
	if (sec)
	{
		n = tkstr.count;
		if (n > size)
			n = size;
		if (n > 0)
			memcpy(sec->data + c, tkstr.data, n);
		get_token();
	}
	else
	{
		int i;
		Type ct;
		ct.t = T_CHAR;
		ct.ref = NULL;
		ct.align = 0;
		n = tkstr.count;
		if (n > size)
			n = size;
		for (i = 0; i < size; i++)
		{
			operand_push(&ct, SC_GLOBAL, (unsigned char)(i < n ? tkstr.data[i] : 0));
			init_variable(&ct, NULL, c + i, 0);
		}
		get_token();
	}
}

static void initializer_zero_local(Type *type, int c)
{
	int size, align, i;
	Type ct;
	size = type_size(type, &align);
	if (size <= 0)
		return;
	ct.t = T_CHAR;
	ct.ref = NULL;
	ct.align = 0;
	for (i = 0; i < size; i++)
	{
		operand_push(&ct, SC_GLOBAL, 0);
		init_variable(&ct, NULL, c + i, 0);
	}
}

static int initializer_paren_is_aggregate(void)
{
	int result = 0;
	int depth = 0;
	if (token != TK_OPENPA)
		return 0;
	tok_capture_begin();
	get_token(); /* '(' */
	depth = 1;
	while (depth > 0 && token != TK_EOF)
	{
		int t = token;
		if (t == KW_STRUCT || t == KW_UNION)
			result = 1;
		else if (t >= TK_IDENT)
		{
			Symbol *sym = sym_search(t);
			if (token_is_typedef(t))
			{
				if (sym && (((sym->type.t & T_BTYPE) == T_STRUCT) ||
				            ((sym->type.t & T_BTYPE) == T_UNION)))
					result = 1;
			}
			else if (sym && (((sym->type.t & T_BTYPE) == T_STRUCT) ||
			                 ((sym->type.t & T_BTYPE) == T_UNION)))
				result = 1;
		}
		get_token();
		if (t == TK_OPENPA)
			depth++;
		else if (t == TK_CLOSEPA)
			depth--;
	}
	tok_capture_rewind();
	return result;
}

static int initializer_is_flat_aggregate(Type *type)
{
	int bt = type->t & T_BTYPE;
	if (bt != T_STRUCT && bt != T_UNION)
		return 0;
	if (token == TK_BEGIN)
		return 0;
	if (token == TK_STAR)
		return 0;
	if (token == TK_OPENPA && initializer_paren_is_aggregate())
		return 0;
	if (token >= TK_IDENT)
	{
		Symbol *s = sym_search(token);
		const char *iname = get_tkstr(token);
		int sbt;
		if (!s)
		{
			if (iname && (!strcmp(iname, "__builtin_va_arg") ||
			              !strcmp(iname, "__builtin_va_start")))
				return 0;
			return 1;
		}
		sbt = s->type.t & T_BTYPE;
		if (sbt == T_STRUCT || sbt == T_UNION)
			return 0;
		if (sbt == T_FUNC && s->type.ref)
		{
			int rbt = s->type.ref->type.t & T_BTYPE;
			if (rbt == T_STRUCT || rbt == T_UNION)
				return 0;
		}
		if (sbt == T_PTR)
		{
			int nxt = decl_peek_next_token();
			if (nxt == TK_POINTSTO || nxt == TK_DOT || nxt == TK_OPENBR)
				return 0;
		}
	}
	return 1;
}

static void initializer_rec(Type *type, int c, Section *sec)
{
	int bt = type->t & T_BTYPE;
	if (type->t & T_ARRAY)
	{
		if (token == TK_CSTR)
		{
			initializer_string(type, c, sec);
			return;
		}
		if (token == TK_BEGIN)
		{
			if (!sec)
				initializer_zero_local(type, c);
			initializer_array(type, c, sec);
			return;
		}
		if ((sec || token != TK_OPENPA) && token != TK_OPENPA)
		{
			initializer_flat(type, c, sec);
			return;
		}
		if (sec && token == TK_OPENPA && initializer_paren_is_aggregate())
		{
			assignment_expression();
			initializer_copy_global(type, c, sec);
			return;
		}
		if (sec && ((bt == T_STRUCT || bt == T_UNION) || bt == T_ARRAY))
		{
			initializer_flat(type, c, sec);
			return;
		}
		assignment_expression();
		init_variable(type, sec, c, 0);
		return;
	}
	if (bt == T_STRUCT || bt == T_UNION)
	{
		if (token == TK_BEGIN)
		{
			if (!sec)
				initializer_zero_local(type, c);
			initializer_struct(type, c, sec);
			return;
		}
		if (sec && token == TK_OPENPA && initializer_paren_is_aggregate())
		{
			assignment_expression();
			initializer_copy_global(type, c, sec);
			return;
		}
		if (sec)
		{
			initializer_flat(type, c, sec);
			return;
		}
		if (initializer_is_flat_aggregate(type))
		{
			initializer_flat(type, c, NULL);
			return;
		}
		assignment_expression();
		init_variable(type, sec, c, 0);
		return;
	}
	if (token == TK_BEGIN)
	{
		/* C99 permits extra braces around scalar initializers. */
		get_token();
		initializer_rec(type, c, sec);
		if (token == TK_COMMA)
			get_token();
		skip(TK_END);
		return;
	}
	if (sec)
	{
		long long cv;
		if (try_const_expr(&cv))
		{
			Type it = int_type;
			operand_push(&it, SC_GLOBAL, cv);
			init_variable(type, sec, c, 0);
			return;
		}
		if (!(type->t & T_ARRAY) &&
		    (bt == T_CHAR || bt == T_SHORT || bt == T_INT || bt == T_LONG ||
		     bt == T_FLOAT || bt == T_DOUBLE || bt == T_LDOUBLE))
		{
			if (try_cf_const_expr(type, &cv))
			{
				operand_push(type, SC_GLOBAL, cv);
				init_variable(type, sec, c, 0);
				return;
			}
		}
	}
	assignment_expression();
	init_variable(type, sec, c, 0);
}

void initializer(Type *type, int c, Section *sec)
{
	if (sec)
		global_init_depth++;
	initializer_rec(type, c, sec);
	if (sec)
		global_init_depth--;
}

/***********************************************************
 * 功能:		类型区分符
 * type(输出):	数据类型
 * 返回值:		是否发现合法的类型区分符
 *
 * <type_specifier>::= <KW_INT> 
 *		| <KW_CHAR> 
 *		| <KW_SHORT> 
 *		| <KW_VOID >
 *		| <struct_specifier>
 **********************************************************/
static int token_is_typedef(int v)
{
	Symbol *s;
	if (v < TK_IDENT)
		return 0;
	s = sym_search(v);
	return s && ((s->r & SC_VALMASK) == SC_TYPEDEF);
}

static void skip_type_qualifiers()
{
	while (token == KW_CONST || token == KW_VOLATILE || token == KW_RESTRICT)
	{
		syntax_state = SNTX_SP;
		get_token();
	}
}

static int enum_tag_names[8192], enum_tag_unsigned[8192], enum_tag_count;
static int enum_tag_lookup(int tag)
{
	int i;
	for (i = 0; i < enum_tag_count; i++)
		if (enum_tag_names[i] == tag)
			return enum_tag_unsigned[i];
	return 0;
}
static void enum_tag_record(int tag, int is_unsigned)
{
	int i;
	if (!tag)
		return;
	for (i = 0; i < enum_tag_count; i++)
		if (enum_tag_names[i] == tag)
		{
			enum_tag_unsigned[i] = is_unsigned;
			return;
		}
	if (enum_tag_count < 8192)
	{
		enum_tag_names[enum_tag_count] = tag;
		enum_tag_unsigned[enum_tag_count] = is_unsigned;
		enum_tag_count++;
	}
}

static void enum_specifier(Type *out)
{
	int tag = 0, name, val, sign, nval;
	int any_neg = 0, nenum = 0;
	Symbol *s;
	out->t = T_INT;
	out->ref = NULL;
	out->align = 0;
	get_token();
	if (token >= TK_IDENT)
	{
		tag = token;
		get_token();
	}
	if (token == TK_BEGIN)
	{
		get_token();
		val = 0;
		while (token != TK_END && token != TK_EOF)
		{
			if (token < TK_IDENT)
				expect("枚举常量名");
			name = token;
			get_token();
			if (token == TK_ASSIGN)
			{
				long long cev;
				get_token();
				if (try_const_expr(&cev))
				{
					nval = (int)cev;
				}
				else
				{
					sign = 1;
					if (token == TK_MINUS) { sign = -1; get_token(); }
					else if (token == TK_PLUS) get_token();
					if (token == TK_CINT)
					{
						nval = sign * tkvalue;
						get_token();
					}
					else if (token >= TK_IDENT)
					{
						s = sym_search(token);
						nval = s ? sign * s->c : 0;
						get_token();
					}
					else
						nval = 0;
				}
				val = nval;
			}
			sym_push(name, &int_type, SC_GLOBAL, val);
			if (val < 0)
				any_neg = 1;
			nenum++;
			val++;
			if (token == TK_COMMA)
			{
				get_token();
				if (token == TK_END)
					break;
			}
			else
				break;
		}
		skip(TK_END);
		if (nenum > 0 && !any_neg)
			out->t = T_INT | T_QUNSIGNED;
		enum_tag_record(tag, (out->t & T_QUNSIGNED) != 0);
	}
	else if (tag && enum_tag_lookup(tag))
		out->t = T_INT | T_QUNSIGNED;
}

static int token_starts_type_name(int t)
{
	if (t == KW_CONST || t == KW_VOLATILE || t == KW_RESTRICT ||
	    t == KW_INLINE || t == KW_NORETURN || t == KW_THREAD_LOCAL ||
	    t == KW_AUTO || t == KW_REGISTER || t == KW_ATOMIC ||
	    t == KW_SIGNED || t == KW_UNSIGNED || t == KW_LONG ||
	    t == KW_SHORT || t == KW_INT || t == KW_CHAR || t == KW_BOOL || t == KW_VOID ||
	    t == KW_FLOAT || t == KW_DOUBLE || t == KW_STRUCT || t == KW_UNION ||
	    t == KW_ENUM || t == KW_TYPEOF || t == KW_TYPEOF_ALT || t == KW_TYPEOF_ALT2 ||
	    t == KW_ATTRIBUTE)
		return 1;
	if (t >= TK_IDENT && token_is_typedef(t))
		return 1;
	return 0;
}

/* typeof(type-name) / typeof(expression); expression result is consumed
 * like sizeof does, preserving top-level qualifiers and array type. */
static void typeof_specifier(Type *out, int outer_qual)
{
	Type inner;
	int tq = 0;
	get_token(); /* typeof */
	skip(TK_OPENPA);
	if (token_starts_type_name(token))
	{
		type_specifier(&inner);
		if (token != TK_CLOSEPA)
			abstract_declarator(&inner);
		skip(TK_CLOSEPA);
	}
	else
	{
		UnevalMark mark;
		uneval_expr_begin(&mark);
		expression();
		inner = optop->type;
		operand_pop();
		uneval_expr_end(&mark);
		skip(TK_CLOSEPA);
	}
	while (token == KW_CONST || token == KW_VOLATILE || token == KW_RESTRICT)
	{
		if (token == KW_CONST) tq |= T_QCONST;
		else if (token == KW_VOLATILE) tq |= T_QVOLATILE;
		else tq |= T_QRESTRICT;
		syntax_state = SNTX_SP;
		get_token();
	}
	*out = inner;
	out->t |= tq | outer_qual;
}

static void alignas_specifier(int *align_out)
{
	int align = 0;
	get_token(); /* _Alignas */
	skip(TK_OPENPA);
	if (token_starts_type_name(token))
	{
		Type ty;
		ty.t = T_INT;
		ty.ref = NULL;
		ty.align = 0;
		if (!type_specifier(&ty))
			error("_Alignas 需要类型名");
		if (token != TK_CLOSEPA)
			abstract_declarator(&ty);
		{
			int a = 1;
			(void)type_size(&ty, &a);
			align = a;
		}
	}
	else
	{
		long long cv;
		if (!try_const_expr(&cv))
			error("_Alignas 需要类型名或常量表达式");
		align = (int)cv;
	}
	skip(TK_CLOSEPA);
	if (align > 0 && (align & (align - 1)) == 0 && align > *align_out)
		*align_out = align;
}

typedef struct GnuAttr
{
	int packed;
	int align;
} GnuAttr;

static void gnu_attr_merge(GnuAttr *dst, GnuAttr *src)
{
	if (src->packed)
		dst->packed = 1;
	if (src->align > dst->align)
		dst->align = src->align;
}

static void gnu_attr_skip_to_close_paren(void)
{
	int depth = 0;
	while (token != TK_EOF)
	{
		if (token == TK_OPENPA)
			depth++;
		else if (token == TK_CLOSEPA)
		{
			if (depth == 0)
				break;
			depth--;
		}
		get_token();
	}
}

/* Parse GNU __attribute__((...)) sequences, preserving only the attributes
 * that affect object layout here (packed and aligned).  All other attributes
 * are parsed and ignored so declarations remain accepted. */
static void parse_gnu_attributes(GnuAttr *out)
{
	while (token == KW_ATTRIBUTE)
	{
		int double_paren = 0;
		get_token();
		if (token != TK_OPENPA)
			continue;
		get_token();
		if (token == TK_OPENPA)
		{
			double_paren = 1;
			get_token();
		}
		while (token != TK_EOF && token != TK_CLOSEPA)
		{
			const char *name;
			int is_packed, is_aligned;
			if (token == TK_COMMA)
			{
				get_token();
				continue;
			}
			if (token < TK_IDENT)
			{
				if (token == TK_OPENPA)
				{
					get_token();
					gnu_attr_skip_to_close_paren();
					if (token == TK_CLOSEPA)
						get_token();
				}
				else
					get_token();
				continue;
			}
			name = get_tkstr(token);
			is_packed = name && (!strcmp(name, "packed") || !strcmp(name, "__packed__"));
			is_aligned = name && (!strcmp(name, "aligned") || !strcmp(name, "__aligned__"));
			get_token();
			if (is_packed)
				out->packed = 1;
			else if (is_aligned && token == TK_OPENPA)
			{
				long long cv = 0;
				get_token();
				if (try_const_expr(&cv))
				{
					if (cv > 0 && (int)cv > out->align)
						out->align = (int)cv;
					if (token == TK_CLOSEPA)
						get_token();
				}
				else
				{
					gnu_attr_skip_to_close_paren();
					if (token == TK_CLOSEPA)
						get_token();
				}
				continue;
			}
			if (token == TK_OPENPA)
			{
				get_token();
				gnu_attr_skip_to_close_paren();
				if (token == TK_CLOSEPA)
					get_token();
			}
		}
		if (token == TK_CLOSEPA)
			get_token();
		if (double_paren && token == TK_CLOSEPA)
			get_token();
	}
}

static void consume_type_attributes(Type *type)
{
	while (token == KW_ATTRIBUTE)
	{
		GnuAttr ga = {0, 0};
		parse_gnu_attributes(&ga);
		if (ga.align > type->align)
			type->align = ga.align;
	}
}

int type_specifier(Type *type)
{
	int base = 0, saw = 0, is_long = 0;
	int qual = 0, is_unsigned = 0, is_signed = 0, is_bool = 0;
	int align_req = 0, saw_attr = 0;
	Type type1;
	type->ref = NULL;
	type->align = 0;
	for (;;)
	{
		if (token == KW_CONST || token == KW_VOLATILE || token == KW_RESTRICT)
		{
			if (token == KW_CONST) qual |= T_QCONST;
			else if (token == KW_VOLATILE) qual |= T_QVOLATILE;
			else qual |= T_QRESTRICT;
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_ALIGNAS)
		{
			alignas_specifier(&align_req);
			continue;
		}
		if (token == KW_ATTRIBUTE)
		{
			GnuAttr ga = {0, 0};
			parse_gnu_attributes(&ga);
			saw_attr = 1;
			if (ga.align > align_req)
				align_req = ga.align;
			continue;
		}
		if (token == KW_INLINE || token == KW_NORETURN || token == KW_THREAD_LOCAL ||
		    token == KW_AUTO || token == KW_REGISTER || token == KW_ATOMIC)
		{
			if (token == KW_ATOMIC && decl_peek_next_token() == TK_OPENPA)
			{
				/* 语法层接受 _Atomic(type-name) 声明形式。 */
				get_token();
				if (token == TK_OPENPA)
				{
					int depth = 1;
					get_token();
					while (token != TK_EOF && depth > 0)
					{
						if (token == TK_OPENPA) depth++;
						else if (token == TK_CLOSEPA) depth--;
						if (depth == 0) break;
						get_token();
					}
					skip(TK_CLOSEPA);
				}
				continue;
			}
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_SIGNED || token == KW_UNSIGNED)
		{
			saw = 1;
			if (token == KW_UNSIGNED) is_unsigned = 1;
			else is_signed = 1;
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_LONG)
		{
			saw = 1;
			is_long++;
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_FLOAT)
		{
			base = T_FLOAT;
			saw = 1;
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_DOUBLE)
		{
			base = T_DOUBLE;
			saw = 1;
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_INT)
		{
			if (!base) base = T_INT;
			saw = 1;
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_SHORT)
		{
			if (!base || base == T_INT) base = T_SHORT;
			saw = 1;
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_CHAR)
		{
			base = T_CHAR;
			saw = 1;
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_BOOL)
		{
			base = T_CHAR;
			is_bool = 1;
			saw = 1;
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_VOID)
		{
			base = T_VOID;
			saw = 1;
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if ((token == KW_TYPEOF || token == KW_TYPEOF_ALT || token == KW_TYPEOF_ALT2) && !saw)
		{
			typeof_specifier(&type1, qual);
			*type = type1;
			if (align_req > type->align) type->align = align_req;
			consume_type_attributes(type);
			return 1;
		}
		if ((token == KW_STRUCT || token == KW_UNION) && !saw)
		{
			struct_specifier(&type1);
			*type = type1;
			type->t |= qual;
			if (align_req > type->align) type->align = align_req;
			skip_type_qualifiers();
			consume_type_attributes(type);
			return 1;
		}
		if (token == KW_ENUM)
		{
			enum_specifier(&type1);
			*type = type1;
			type->t |= qual;
			if (align_req > type->align) type->align = align_req;
			skip_type_qualifiers();
			consume_type_attributes(type);
			return 1;
		}
		if (token >= TK_IDENT && token_is_typedef(token) && !saw)
		{
			Symbol *s = sym_search(token);
			*type = s->type;
			type->t |= qual;
			if (align_req > type->align) type->align = align_req;
			syntax_state = SNTX_SP;
			get_token();
			skip_type_qualifiers();
			consume_type_attributes(type);
			return 1;
		}
		break;
	}
	if (!saw)
	{
		/* 仅带限定符/对齐说明符/属性的类型名或声明：隐式 int。 */
		if (qual || align_req || saw_attr)
		{
			type->t = T_INT | qual;
			type->ref = NULL;
			if (align_req > type->align) type->align = align_req;
			return 1;
		}
		return 0;
	}
	if (base == T_FLOAT)
		type->t = T_FLOAT;
	else if (base == T_DOUBLE)
		type->t = is_long ? T_LDOUBLE : T_DOUBLE;
	else if (is_long)
		type->t = T_LONG | (is_long >= 2 ? T_QLONGLONG : 0);
	else
		type->t = base ? base : T_INT;
	if (is_bool)
		type->t |= T_QBOOL;
	if (is_unsigned)
		type->t |= T_QUNSIGNED;
	else if (is_signed && (type->t & T_BTYPE) == T_CHAR)
		type->t |= T_QSIGNED;
	type->t |= qual;
	type->ref = NULL;
	if (align_req > type->align) type->align = align_req;
	return 1;
}

/***********************************************************
 * 功能:		解析结构区分符
 * type(输出):	结构类型
 *
 * <struct_specifier>::= 
 *	<KW_STRUCT><IDENTIFIER><TK_BEGIN><struct_declaration_list><TK_END> 
 *		| <KW_STRUCT><IDENTIFIER>
 **********************************************************/
static int struct_decl_is_union;
static int struct_decl_maxsize;
static int struct_decl_is_packed;
static int anon_group_next_id;

static void relayout_struct_type(Type *type)
{
	Symbol *s = type ? type->ref : NULL;
	Symbol *m;
	int maxalign = 1, offset = 0, maxsize = 0, bitpos = 0;
	int is_union = type && ((type->t & T_BTYPE) == T_UNION);
	if (!s)
		return;
	for (m = s->next; m; m = m->next)
	{
		int size, align;
		size = type_size(&m->type, &align);
		if ((m->type.t & T_ARRAY) && m->type.ref && m->type.ref->c < 0)
			size = 0;
		if (align < 1)
			align = 1;
		if (s->packed && m->type.align <= 0)
			align = 1;
		if (align > maxalign)
			maxalign = align;
		if (m->bit_width > 0 && size > 0)
		{
			if (is_union)
			{
				m->c = 0;
				m->bit_offset = 0;
				if (size > maxsize)
					maxsize = size;
			}
			else
			{
				int abs_bit;
				if (!s->packed)
				{
					int unit_bits = size * 8;
					int unit_start = (bitpos / unit_bits) * unit_bits;
					if (bitpos + m->bit_width > unit_start + unit_bits)
						bitpos = unit_start + unit_bits;
				}
				abs_bit = bitpos;
				m->c = abs_bit / 8;
				m->bit_offset = abs_bit % 8;
				bitpos += m->bit_width;
				offset = (bitpos + 7) / 8;
			}
			continue;
		}
		if (is_union)
		{
			m->c = 0;
			if (size > maxsize)
				maxsize = size;
		}
		else
		{
			offset = calc_align((bitpos + 7) / 8, align);
			m->c = offset;
			offset += size;
			bitpos = offset * 8;
		}
	}
	s->r = maxalign;
	s->c = calc_align(is_union ? maxsize : (bitpos + 7) / 8, maxalign);
}

static void apply_struct_alignment(Symbol *s, int align)
{
	if (!s || align <= 0)
		return;
	if (align > s->r)
		s->r = align;
	s->c = calc_align(s->c, s->r);
}

void struct_specifier(Type *type)
{
	int is_union = (token == KW_UNION);
	int v = 0;
	Symbol *s = NULL;
	Type type1;
	GnuAttr pre_attr = {0, 0};
	GnuAttr post_attr = {0, 0};
	GnuAttr all_attr = {0, 0};

	type->align = 0;
	type1.align = 0;
	get_token();
	if (token == KW_ATTRIBUTE)
		parse_gnu_attributes(&pre_attr);
	if (token >= TK_IDENT)
	{
		v = token;
		get_token();
	}
	if (token == KW_ATTRIBUTE)
	{
		GnuAttr ga = {0, 0};
		parse_gnu_attributes(&ga);
		gnu_attr_merge(&pre_attr, &ga);
	}
	if (token == TK_BEGIN)
	{
		if (v)
		{
			s = struct_search(v);
			if (!s || s->c != -1)
			{
				type1.t = T_STRUCT;
				type1.ref = NULL;
				s = sym_push(v | SC_STRUCT, &type1, 0, -1);
				s->r = 0;
			}
		}
		else
		{
			type1.t = T_STRUCT;
			type1.ref = NULL;
			s = sym_push(SC_ANOM, &type1, 0, -1);
			s->r = 0;
		}
		type->t = is_union ? T_UNION : T_STRUCT;
		type->ref = s;
		if (pre_attr.packed)
			s->packed = 1;
		struct_declaration_list(type);
		if (token == KW_ATTRIBUTE)
			parse_gnu_attributes(&post_attr);
		all_attr = pre_attr;
		gnu_attr_merge(&all_attr, &post_attr);
		if (all_attr.packed && !s->packed)
		{
			s->packed = 1;
			relayout_struct_type(type);
		}
		if (all_attr.align > 0)
			apply_struct_alignment(s, all_attr.align);
	}
	else
	{
		if (!v)
			error("缺少结构体名");
		s = struct_search(v);
		if (!s)
		{
			type1.t = T_STRUCT;
			type1.ref = NULL;
			s = sym_push(v | SC_STRUCT, &type1, 0, -1);
			s->r = 0;
		}
		type->t = is_union ? T_UNION : T_STRUCT;
		type->ref = s;
		if (token == KW_ATTRIBUTE)
		{
			GnuAttr ga = {0, 0};
			parse_gnu_attributes(&ga);
			gnu_attr_merge(&pre_attr, &ga);
		}
		if (pre_attr.align > type->align)
			type->align = pre_attr.align;
	}
}

/***********************************************************
 * 功能:		解析结构/联合声明符表
 **********************************************************/
void struct_declaration_list(Type *type)
{
	int maxalign, offset, bitpos;
	int old_union = struct_decl_is_union;
	int old_maxsize = struct_decl_maxsize;
	int old_packed = struct_decl_is_packed;
	int my_union;
	Symbol *s, **ps;

	s = type->ref;
	syntax_state = SNTX_LF_HT;
	syntax_level++;
	get_token();
	maxalign = 1;
	offset = 0;
	bitpos = 0;
	my_union = ((type->t & T_BTYPE) == T_UNION);
	struct_decl_is_union = my_union;
	struct_decl_maxsize = 0;
	if (s && scc_pragma_pack == 1)
		s->packed = 1;
	struct_decl_is_packed = (s && s->packed);
	s->next = NULL;
	ps = &s->next;
	while (token != TK_END && token != TK_EOF)
	{
		struct_declaration(&maxalign, &offset, &bitpos, &ps);
	}
	skip(TK_END);
	syntax_level--;
	syntax_state = SNTX_LF_HT;
	if (my_union)
		s->c = calc_align(struct_decl_maxsize, maxalign);
	else
		s->c = calc_align((bitpos + 7) / 8, maxalign);
	s->r = maxalign;
	struct_decl_is_union = old_union;
	struct_decl_maxsize = old_maxsize;
	struct_decl_is_packed = old_packed;
}

static long long parse_bitfield_width(void)
{
	long long bit_width = 0;
	if (!try_const_expr(&bit_width)) {
		assignment_expression();
		if ((optop->r & (SC_VALMASK | SC_LVAL | SC_SYM)) == SC_GLOBAL)
			bit_width = optop->value;
		operand_pop();
	}
	return bit_width;
}

/***********************************************************
 * 功能:		解析结构/联合成员声明
 **********************************************************/
void struct_declaration(int *maxalign,int *offset,int *bitpos,Symbol ***ps)
{
	int v, size, align, force_align, here_off, base_off;
	Symbol *ss, *cs, *copy;
	Type type1, btype;

	if (!type_specifier(&btype))
		expect("<类型区分符>");

	if (((btype.t & T_BTYPE) == T_STRUCT || (btype.t & T_BTYPE) == T_UNION)
	    && token == TK_SEMICOLON)
	{
		Symbol *child = btype.ref;
		size = type_size(&btype, &align);
		if (align < 1)
			align = 1;
		if (struct_decl_is_packed && btype.align <= 0)
			align = 1;
		if (align > *maxalign)
			*maxalign = align;
		if (struct_decl_is_union)
		{
			base_off = 0;
			if (size > struct_decl_maxsize)
				struct_decl_maxsize = size;
		}
		else
		{
			*offset = calc_align((*bitpos + 7) / 8, align);
			base_off = *offset;
			*offset += size;
			*bitpos = *offset * 8;
		}
		{
			int first_child = 1;
			int gid = ++anon_group_next_id;
			int group_union = ((btype.t & T_BTYPE) == T_UNION);
			for (cs = child ? child->next : NULL; cs != NULL; cs = cs->next)
			{
				copy = sym_push((cs->v & ~SC_MEMBER) | SC_MEMBER,
				                &cs->type, 0, base_off + cs->c);
				copy->init_skip = cs->init_skip ||
					(group_union && !first_child);
				copy->anon_group = gid;
				copy->anon_group_union = group_union;
				copy->bit_width = cs->bit_width;
				copy->bit_offset = cs->bit_offset;
				**ps = copy;
				*ps = &copy->next;
				first_child = 0;
			}
		}
		skip(TK_SEMICOLON);
		return;
	}

	while (1)
	{
		int is_bitfield = 0;
		long long bit_width = 0;
		v = 0;
		type1 = btype;
		force_align = 0;
		if (token == TK_COLON)
		{
			/* anonymous bit-field padding, e.g. int : 3; */
			is_bitfield = 1;
			get_token();
			bit_width = parse_bitfield_width();
		}
		else
		{
			declarator(&type1, &v, &force_align);
			if (token == TK_COLON)
			{
				is_bitfield = 1;
				get_token();
				bit_width = parse_bitfield_width();
			}
		}
		if (is_bitfield)
		{
			int req_align = 0;
			size = type_size(&type1, &align);
			if (force_align & ALIGN_SET)
				req_align = force_align & ~ALIGN_SET;
			else if (type1.align > 0)
				req_align = type1.align;
			if (struct_decl_is_packed)
				align = 1;
			else if (req_align > 0)
				align = req_align;
			if (align < 1)
				align = 1;
			if (align > *maxalign)
				*maxalign = align;
			if (struct_decl_is_union)
			{
				here_off = 0;
				if (size > struct_decl_maxsize)
					struct_decl_maxsize = size;
				if (v != 0)
				{
					ss = sym_push(v | SC_MEMBER, &type1, 0, here_off);
					if (bit_width > 0 && bit_width <= 64)
					{
						ss->bit_width = (int)bit_width;
						ss->bit_offset = 0;
					}
					**ps = ss;
					*ps = &ss->next;
				}
			}
			else if (bit_width == 0)
			{
				/* Zero-width unnamed bit-field advances to the next unit. */
				if (size > 0)
					*bitpos = calc_align(*bitpos, size * 8);
				*offset = (*bitpos + 7) / 8;
			}
			else
			{
				int abs_bit;
				if (!struct_decl_is_packed)
				{
					if (req_align > 0)
					{
						*bitpos = calc_align(*bitpos, req_align * 8);
						if (req_align > *maxalign)
							*maxalign = req_align;
					}
					if (size > 0)
					{
						int unit_bits = size * 8;
						int unit_start = (*bitpos / unit_bits) * unit_bits;
						if (*bitpos + (int)bit_width > unit_start + unit_bits)
							*bitpos = unit_start + unit_bits;
					}
				}
				else if (req_align > 1)
				{
					*bitpos = calc_align(*bitpos, 8);
				}
				abs_bit = *bitpos;
				here_off = abs_bit / 8;
				*bitpos += (int)bit_width;
				*offset = (*bitpos + 7) / 8;
				if (v != 0)
				{
					ss = sym_push(v | SC_MEMBER, &type1, 0, here_off);
					if (bit_width > 0 && bit_width <= 64)
					{
						ss->bit_width = (int)bit_width;
						ss->bit_offset = abs_bit % 8;
					}
					**ps = ss;
					*ps = &ss->next;
				}
			}
		}
		else
		{
			size = type_size(&type1, &align);
			if ((type1.t & T_ARRAY) && type1.ref && type1.ref->c < 0)
				size = 0; /* flexible array member */
			if (force_align & ALIGN_SET)
				align = force_align & ~ALIGN_SET;
			else if (struct_decl_is_packed && type1.align <= 0)
				align = 1;
			if (align < 1)
				align = 1;
			if (align > *maxalign)
				*maxalign = align;
			if (struct_decl_is_union)
			{
				here_off = 0;
				if (size > struct_decl_maxsize)
					struct_decl_maxsize = size;
			}
			else
			{
				*offset = calc_align((*bitpos + 7) / 8, align);
				here_off = *offset;
				*offset += size;
				*bitpos = *offset * 8;
			}
			ss = sym_push(v | SC_MEMBER, &type1, 0, here_off);
			**ps = ss;
			*ps = &ss->next;
		}
		if (token == TK_SEMICOLON || token == TK_EOF)
			break;
		skip(TK_COMMA);
	}
	syntax_state = SNTX_LF_HT;
	skip(TK_SEMICOLON);
}

/***********************************************************
 * 功能:				解析声明符
 * type:				数据类型
 * v(输出):				单词编号
 * force_align(输出):	强制对齐粒度
 *
 * <declarator>::={<pointer>}{<function_calling_convention>}
 *	{<struct_member_alignment>}<direct_declarator>
 *
 * <pointer>::=<TK_STAR>	
 **********************************************************/
typedef struct DeclNode
{
	int kind; /* 0 name, 1 ptr, 2 array, 3 func */
	int name;
	int n;
	int func_call;
	int qual;
	int variadic;
	int attr_align;
	int attr_packed;
	void *vla_dim;
	Symbol *params;
	struct DeclNode *child;
} DeclNode;

static long long ce_expression(void);
static int ce_failed;

/* Typed integer constant expression evaluator.  It tracks width, signedness
 * and pointer scaling so array bounds, enum values, case labels and static
 * initializers follow the usual arithmetic conversions. */
typedef struct
{
    unsigned long long v;
    int uns;
    int sz;
    int ptr;
    int ptr_sz;
} CV;

static CV cv_mk(unsigned long long v, int sz, int uns)
{
    CV r;
    r.v = v;
    r.sz = sz;
    r.uns = uns;
    r.ptr = 0;
    r.ptr_sz = 1;
    if (sz == 1) r.v &= 0xffULL;
    else if (sz == 2) r.v &= 0xffffULL;
    else if (sz == 4) r.v &= 0xffffffffULL;
    return r;
}

static CV cv_ptr(unsigned long long v, int ptr_sz)
{
    CV r = cv_mk(v, 8, 1);
    r.ptr = 1;
    r.ptr_sz = ptr_sz > 0 ? ptr_sz : 1;
    return r;
}

static long long cv_signed(CV a)
{
    if (a.ptr || a.uns)
        return (long long)a.v;
    switch (a.sz)
    {
    case 1: return (signed char)a.v;
    case 2: return (short)a.v;
    case 4: return (int)a.v;
    default: return (long long)a.v;
    }
}

static unsigned long long cv_unsigned(CV a)
{
    if (!a.ptr && !a.uns && a.sz < 8)
        return (unsigned long long)cv_signed(a) & ((a.sz == 4) ? 0xffffffffULL : ((a.sz == 2) ? 0xffffULL : 0xffULL));
    return a.v;
}

static CV cv_convert(CV a, int sz, int uns)
{
    unsigned long long bits = a.ptr ? a.v : (a.uns ? cv_unsigned(a) : (unsigned long long)cv_signed(a));
    return cv_mk(bits, sz < 4 ? 4 : sz, uns);
}

static void cv_common(CV a, CV b, int *sz, int *uns)
{
    int as = a.ptr ? 8 : (a.sz < 4 ? 4 : a.sz);
    int bs = b.ptr ? 8 : (b.sz < 4 ? 4 : b.sz);
    int au = a.ptr || a.uns;
    int bu = b.ptr || b.uns;
    if (as > bs) { *sz = as; *uns = au; }
    else if (bs > as) { *sz = bs; *uns = bu; }
    else { *sz = as; *uns = au || bu; }
}

static int cv_truth(CV a)
{
    return a.ptr ? (a.v != 0) : (a.uns ? (cv_unsigned(a) != 0) : (cv_signed(a) != 0));
}

static CV cv_cast_type(Type *ct, CV v)
{
    int bt = ct->t & T_BTYPE;
    int sz, al, uns;
    if ((ct->t & T_ARRAY) || bt == T_PTR || bt == T_FUNC)
    {
        int psz = 1;
        if (ct->ref && (ct->t & T_ARRAY))
            psz = type_size(&ct->ref->type, &al);
        else if (ct->ref && bt == T_PTR)
            psz = type_size(&ct->ref->type, &al);
        if (psz <= 0)
            psz = 1;
        return cv_ptr((unsigned long long)cv_signed(v), psz);
    }
    sz = type_size(ct, &al);
    if (sz <= 0)
        sz = 8;
    if (sz < 4)
        sz = bt == T_CHAR ? 1 : (bt == T_SHORT ? 2 : sz);
    uns = (ct->t & T_QUNSIGNED) != 0;
    if (bt == T_CHAR && (ct->t & T_QBOOL))
        return cv_mk(cv_truth(v) ? 1 : 0, 1, 1);
    {
        unsigned long long bits = v.ptr ? v.v : (v.uns ? cv_unsigned(v) : (unsigned long long)cv_signed(v));
        return cv_mk(bits, sz, uns);
    }
}

static CV cv_conditional(int comma_ok);

static CV cv_primary(void)
{
    CV v = cv_mk(0, 4, 0);
    if (ce_failed)
        return v;
    if (token == TK_CINT)
    {
        unsigned long long uv = (unsigned long long)tkvalue64;
        int sz = 4, uns = tkint_unsigned;
        if (!uns)
        {
            if (uv <= 0x7fffffffULL) { sz = 4; uns = 0; }
            else if (tkint_hex && uv <= 0xffffffffULL) { sz = 4; uns = 1; }
            else if (uv <= 0x7fffffffffffffffULL) { sz = 8; uns = 0; }
            else { sz = 8; uns = 1; }
        }
        else
            sz = (tkint_long >= 1 || uv > 0xffffffffULL) ? 8 : 4;
        v = cv_mk(uv, sz, uns);
        get_token();
        return v;
    }
    if (token == TK_CCHAR)
    {
        v = cv_mk((unsigned long long)(long long)tkvalue, 4, 0);
        get_token();
        return v;
    }
    if (token >= TK_IDENT)
    {
        Symbol *sym = sym_search(token);
        if (sym && sym->r == SC_GLOBAL &&
            (sym->type.t & T_BTYPE) != T_FUNC && !(sym->type.t & T_ARRAY))
        {
            v = cv_mk((unsigned long long)sym->c, 4, 0);
            get_token();
            return v;
        }
        ce_failed = 1;
        return v;
    }
    ce_failed = 1;
    return v;
}

static CV cv_unary(void)
{
    if (ce_failed)
        return cv_mk(0, 4, 0);
    if (token == TK_PLUS)
    {
        CV v;
        get_token();
        v = cv_unary();
        if (v.sz < 4 && !v.ptr)
            v = cv_convert(v, 4, v.uns);
        return v;
    }
    if (token == TK_MINUS)
    {
        CV v;
        int uns;
        get_token();
        v = cv_unary();
        if (v.ptr)
            return cv_mk(0ULL - v.v, 8, 1);
        uns = v.uns;
        if (v.sz < 4)
            v = cv_convert(v, 4, uns);
        if (uns)
            return cv_mk(0ULL - cv_unsigned(v), v.sz, 1);
        return cv_mk((unsigned long long)(-cv_signed(v)), v.sz, 0);
    }
    if (token == TK_TILDE)
    {
        CV v;
        get_token();
        v = cv_unary();
        if (v.sz < 4 && !v.ptr)
            v = cv_convert(v, 4, v.uns);
        return cv_mk(~(v.uns ? cv_unsigned(v) : (unsigned long long)cv_signed(v)), v.sz, v.uns);
    }
    if (token == TK_NOT)
    {
        CV v;
        get_token();
        v = cv_unary();
        return cv_mk(cv_truth(v) ? 0 : 1, 4, 0);
    }
    if (token == TK_OPENPA)
    {
        CV v;
        get_token();
        if (is_type_specifier(token) || token == KW_TYPEDEF)
        {
            Type ct;
            if (!type_specifier(&ct)) { ce_failed = 1; return cv_mk(0, 4, 0); }
            if (token != TK_CLOSEPA)
                abstract_declarator(&ct);
            if (token != TK_CLOSEPA) { ce_failed = 1; return cv_mk(0, 4, 0); }
            get_token();
            v = cv_unary();
            return cv_cast_type(&ct, v);
        }
        v = cv_conditional(1);
        if (token != TK_CLOSEPA) { ce_failed = 1; return cv_mk(0, 4, 0); }
        get_token();
        return v;
    }
    return cv_primary();
}

static CV cv_mul(void)
{
    CV v = cv_unary();
    while (!ce_failed && (token == TK_STAR || token == TK_DIVIDE || token == TK_MOD))
    {
        int op = token;
        CV r;
        get_token();
        r = cv_unary();
        if (ce_failed)
            break;
        if (op == TK_STAR)
        {
            int sz, uns;
            cv_common(v, r, &sz, &uns);
            if (uns) v = cv_mk(cv_unsigned(cv_convert(v, sz, 1)) * cv_unsigned(cv_convert(r, sz, 1)), sz, 1);
            else v = cv_mk((unsigned long long)(cv_signed(cv_convert(v, sz, 0)) * cv_signed(cv_convert(r, sz, 0))), sz, 0);
        }
        else
        {
            int sz, uns;
            cv_common(v, r, &sz, &uns);
            if (uns)
            {
                unsigned long long a = cv_unsigned(cv_convert(v, sz, 1));
                unsigned long long b = cv_unsigned(cv_convert(r, sz, 1));
                v = cv_mk(b ? (op == TK_DIVIDE ? a / b : a % b) : 0, sz, 1);
            }
            else
            {
                long long a = cv_signed(cv_convert(v, sz, 0));
                long long b = cv_signed(cv_convert(r, sz, 0));
                v = cv_mk(b ? (unsigned long long)(op == TK_DIVIDE ? a / b : a % b) : 0, sz, 0);
            }
        }
    }
    return v;
}

static CV cv_add(void)
{
    CV v = cv_mul();
    while (!ce_failed && (token == TK_PLUS || token == TK_MINUS))
    {
        int op = token;
        CV r;
        get_token();
        r = cv_mul();
        if (ce_failed)
            break;
        if (v.ptr && r.ptr)
        {
            long long d = (long long)v.v - (long long)r.v;
            if (op == TK_MINUS && v.ptr_sz)
                d /= v.ptr_sz;
            v = cv_mk((unsigned long long)d, 8, 0);
        }
        else if (v.ptr)
        {
            long long n = cv_signed(r);
            v = cv_ptr(op == TK_PLUS ? (unsigned long long)((long long)v.v + n * v.ptr_sz)
                                     : (unsigned long long)((long long)v.v - n * v.ptr_sz), v.ptr_sz);
        }
        else if (r.ptr && op == TK_PLUS)
        {
            long long n = cv_signed(v);
            v = cv_ptr((unsigned long long)((long long)r.v + n * r.ptr_sz), r.ptr_sz);
        }
        else
        {
            int sz, uns;
            cv_common(v, r, &sz, &uns);
            if (op == TK_PLUS)
                v = cv_mk(cv_unsigned(cv_convert(v, sz, 1)) + cv_unsigned(cv_convert(r, sz, 1)), sz, uns);
            else
                v = cv_mk(cv_unsigned(cv_convert(v, sz, 1)) - cv_unsigned(cv_convert(r, sz, 1)), sz, uns);
        }
    }
    return v;
}

static CV cv_shift(void)
{
    CV v = cv_add();
    while (!ce_failed && (token == TK_SHL || token == TK_SHR))
    {
        int op = token;
        CV r;
        int sz, uns;
        unsigned long long sh;
        get_token();
        r = cv_add();
        if (ce_failed)
            break;
        if (v.sz < 4 && !v.ptr)
            v = cv_convert(v, 4, v.uns);
        sz = v.ptr ? 8 : v.sz;
        uns = v.ptr || v.uns;
        sh = cv_unsigned(r) & (unsigned)(sz * 8 - 1);
        if (op == TK_SHL)
            v = cv_mk(cv_unsigned(v) << sh, sz, uns);
        else if (uns)
            v = cv_mk(cv_unsigned(v) >> sh, sz, 1);
        else
            v = cv_mk((unsigned long long)(cv_signed(v) >> sh), sz, 0);
    }
    return v;
}

static CV cv_rel(void)
{
    CV v = cv_shift();
    while (!ce_failed && (token == TK_LT || token == TK_GT || token == TK_LEQ || token == TK_GEQ))
    {
        int op = token;
        CV r;
        int res, sz, uns;
        get_token();
        r = cv_shift();
        if (ce_failed)
            break;
        cv_common(v, r, &sz, &uns);
        if (uns)
        {
            unsigned long long a = cv_unsigned(cv_convert(v, sz, 1));
            unsigned long long b = cv_unsigned(cv_convert(r, sz, 1));
            res = op == TK_LT ? a < b : op == TK_GT ? a > b : op == TK_LEQ ? a <= b : a >= b;
        }
        else
        {
            long long a = cv_signed(cv_convert(v, sz, 0));
            long long b = cv_signed(cv_convert(r, sz, 0));
            res = op == TK_LT ? a < b : op == TK_GT ? a > b : op == TK_LEQ ? a <= b : a >= b;
        }
        v = cv_mk(res ? 1 : 0, 4, 0);
    }
    return v;
}

static CV cv_eq(void)
{
    CV v = cv_rel();
    while (!ce_failed && (token == TK_EQ || token == TK_NEQ))
    {
        int op = token;
        CV r;
        int eq, sz, uns;
        get_token();
        r = cv_rel();
        if (ce_failed)
            break;
        cv_common(v, r, &sz, &uns);
        if (uns)
            eq = cv_unsigned(cv_convert(v, sz, 1)) == cv_unsigned(cv_convert(r, sz, 1));
        else
            eq = cv_signed(cv_convert(v, sz, 0)) == cv_signed(cv_convert(r, sz, 0));
        v = cv_mk((op == TK_EQ) == (eq != 0) ? 1 : 0, 4, 0);
    }
    return v;
}

static CV cv_bitand(void)
{
    CV v = cv_eq();
    while (!ce_failed && token == TK_AND)
    {
        CV r;
        int sz, uns;
        get_token();
        r = cv_eq();
        cv_common(v, r, &sz, &uns);
        v = cv_mk(cv_unsigned(cv_convert(v, sz, 1)) & cv_unsigned(cv_convert(r, sz, 1)), sz, uns);
    }
    return v;
}

static CV cv_bitxor(void)
{
    CV v = cv_bitand();
    while (!ce_failed && token == TK_XOR)
    {
        CV r;
        int sz, uns;
        get_token();
        r = cv_bitand();
        cv_common(v, r, &sz, &uns);
        v = cv_mk(cv_unsigned(cv_convert(v, sz, 1)) ^ cv_unsigned(cv_convert(r, sz, 1)), sz, uns);
    }
    return v;
}

static CV cv_bitor(void)
{
    CV v = cv_bitxor();
    while (!ce_failed && token == TK_OR)
    {
        CV r;
        int sz, uns;
        get_token();
        r = cv_bitxor();
        cv_common(v, r, &sz, &uns);
        v = cv_mk(cv_unsigned(cv_convert(v, sz, 1)) | cv_unsigned(cv_convert(r, sz, 1)), sz, uns);
    }
    return v;
}

static CV cv_conditional(int comma_ok)
{
    CV v = cv_bitor();
    while (!ce_failed && (token == TK_AND_AND || token == TK_OR_OR))
    {
        int op = token;
        CV r;
        int a, b, res;
        get_token();
        r = cv_bitor();
        if (ce_failed)
            break;
        a = cv_truth(v);
        b = cv_truth(r);
        res = op == TK_AND_AND ? (a && b) : (a || b);
        v = cv_mk(res ? 1 : 0, 4, 0);
    }
    if (!ce_failed && token == TK_QUESTION)
    {
        CV a, b;
        int cond = cv_truth(v);
        get_token();
        a = cv_conditional(1);
        if (token != TK_COLON) { ce_failed = 1; return cv_mk(0, 4, 0); }
        get_token();
        b = cv_conditional(0);
        if (a.ptr || b.ptr)
        {
            CV p = a.ptr ? a : b;
            CV other = a.ptr ? b : a;
            if (!other.ptr && other.v == 0)
                v = cond ? (a.ptr ? a : cv_ptr(0, p.ptr_sz))
                         : (b.ptr ? b : cv_ptr(0, p.ptr_sz));
            else
                v = cond ? a : b;
        }
        else
        {
            int sz, uns;
            cv_common(a, b, &sz, &uns);
            v = cond ? cv_convert(a, sz, uns) : cv_convert(b, sz, uns);
        }
    }
    if (!ce_failed && comma_ok)
    {
        while (token == TK_COMMA)
        {
            get_token();
            v = cv_conditional(0);
        }
    }
    return v;
}

static long long ce_expression(void)
{
    CV v;
    ce_failed = 0;
    v = cv_conditional(0);
    if (ce_failed)
        return 0;
    if (v.ptr)
        return (long long)v.v;
    return v.uns ? (long long)cv_unsigned(v) : cv_signed(v);
}

/* Compile-time floating constant expression evaluator used for scalar global
 * initializers.  It supports the C operator subset needed by constant
 * arithmetic expressions (including casts, conditional and comma inside
 * parentheses) and returns the raw bit pattern for the target type. */
typedef struct { int flt; long double f; long long i; } CfVal;

static CfVal cf_int(long long v)
{
    CfVal r;
    r.flt = 0;
    r.f = (long double)v;
    r.i = v;
    return r;
}

static CfVal cf_flt(long double v)
{
    CfVal r;
    r.flt = 1;
    r.f = v;
    r.i = 0;
    return r;
}

static long double cf_as_flt(CfVal a)
{
    return a.flt ? a.f : (long double)a.i;
}

static long long cf_as_int(CfVal a)
{
    return a.flt ? (long long)a.f : a.i;
}

static CfVal cf_convert_cast(Type *ct, CfVal v)
{
    int bt = ct->t & T_BTYPE;
    int sz, al, uns;
    if (bt == T_FLOAT || bt == T_DOUBLE || bt == T_LDOUBLE)
    {
        if (bt == T_FLOAT)
            return cf_flt((long double)(float)cf_as_flt(v));
        if (bt == T_DOUBLE)
            return cf_flt((long double)(double)cf_as_flt(v));
        return cf_flt(cf_as_flt(v));
    }
    if (ct->t & T_ARRAY || bt == T_PTR || bt == T_FUNC)
        return cf_int(cf_as_int(v));
    {
        long long x = cf_as_int(v);
        sz = type_size(ct, &al);
        uns = (ct->t & T_QUNSIGNED) != 0;
        if (bt == T_CHAR && (ct->t & T_QBOOL))
            return cf_int(x != 0);
        if (sz == 1)
            x = uns ? (unsigned char)x : (signed char)x;
        else if (sz == 2)
            x = uns ? (unsigned short)x : (short)x;
        else if (sz == 4)
            x = uns ? (unsigned int)x : (int)x;
        return cf_int(x);
    }
}

static CfVal cf_expression(int comma_ok);
static int cf_failed;

static CfVal cf_primary(void)
{
    CfVal v = cf_int(0);
    if (cf_failed)
        return v;
    if (token == TK_CINT)
    {
        v = cf_int(tkvalue64);
        get_token();
        return v;
    }
    if (token == TK_CCHAR)
    {
        v = cf_int(tkvalue);
        get_token();
        return v;
    }
    if (token == TK_CFLOAT)
    {
        if (tkfloat_kind == 1)
        {
            unsigned int fb = (unsigned int)tkvalue64;
            float f;
            memcpy(&f, &fb, sizeof(f));
            v = cf_flt((long double)f);
        }
        else
        {
            unsigned long long db = (unsigned long long)tkvalue64;
            double d;
            memcpy(&d, &db, sizeof(d));
            v = cf_flt((long double)d);
        }
        get_token();
        return v;
    }
    if (token == TK_OPENPA)
    {
        get_token();
        v = cf_expression(1);
        if (token != TK_CLOSEPA)
        {
            cf_failed = 1;
            return cf_int(0);
        }
        get_token();
        return v;
    }
    cf_failed = 1;
    return cf_int(0);
}

static CfVal cf_unary(void)
{
    if (cf_failed)
        return cf_int(0);
    if (token == TK_PLUS)
    {
        CfVal v;
        get_token();
        v = cf_unary();
        if (!v.flt)
            v = cf_int(v.i);
        return v;
    }
    if (token == TK_MINUS)
    {
        CfVal v;
        get_token();
        v = cf_unary();
        return v.flt ? cf_flt(-v.f) : cf_int(-v.i);
    }
    if (token == TK_TILDE)
    {
        long long x;
        get_token();
        x = cf_as_int(cf_unary());
        return cf_int(~x);
    }
    if (token == TK_NOT)
    {
        CfVal v;
        get_token();
        v = cf_unary();
        return cf_int(v.flt ? (v.f == 0) : (v.i == 0));
    }
    if (token == TK_OPENPA)
    {
        CfVal v;
        get_token();
        if (is_type_specifier(token) || token == KW_TYPEDEF)
        {
            Type ct;
            if (!type_specifier(&ct))
            {
                cf_failed = 1;
                return cf_int(0);
            }
            if (token != TK_CLOSEPA)
                abstract_declarator(&ct);
            if (token != TK_CLOSEPA)
            {
                cf_failed = 1;
                return cf_int(0);
            }
            get_token();
            v = cf_unary();
            return cf_convert_cast(&ct, v);
        }
        v = cf_expression(1);
        if (token != TK_CLOSEPA)
        {
            cf_failed = 1;
            return cf_int(0);
        }
        get_token();
        return v;
    }
    return cf_primary();
}

static CfVal cf_mul(void)
{
    CfVal v = cf_unary();
    while (!cf_failed && (token == TK_STAR || token == TK_DIVIDE || token == TK_MOD))
    {
        int op = token;
        CfVal r;
        get_token();
        r = cf_unary();
        if (cf_failed)
            break;
        if (op == TK_MOD)
        {
            long long a = cf_as_int(v), b = cf_as_int(r);
            v = cf_int(b ? a % b : 0);
        }
        else if (v.flt || r.flt)
        {
            long double a = cf_as_flt(v), b = cf_as_flt(r);
            if (op == TK_STAR)
                v = cf_flt(a * b);
            else if (b != 0)
                v = cf_flt(a / b);
            else
                cf_failed = 1;
        }
        else if (op == TK_STAR)
            v = cf_int(v.i * r.i);
        else if (r.i)
            v = cf_int(v.i / r.i);
        else
            v = cf_int(0);
    }
    return v;
}

static CfVal cf_add(void)
{
    CfVal v = cf_mul();
    while (!cf_failed && (token == TK_PLUS || token == TK_MINUS))
    {
        int op = token;
        CfVal r;
        get_token();
        r = cf_mul();
        if (cf_failed)
            break;
        if (v.flt || r.flt)
        {
            long double a = cf_as_flt(v), b = cf_as_flt(r);
            v = cf_flt(op == TK_PLUS ? a + b : a - b);
        }
        else
            v = cf_int(op == TK_PLUS ? v.i + r.i : v.i - r.i);
    }
    return v;
}

static CfVal cf_shift(void)
{
    CfVal v = cf_add();
    while (!cf_failed && (token == TK_SHL || token == TK_SHR))
    {
        int op = token;
        long long a, b;
        get_token();
        b = cf_as_int(cf_add());
        a = cf_as_int(v);
        v = cf_int(op == TK_SHL ? (long long)((unsigned long long)a << (b & 63))
                                : (a >> (b & 63)));
    }
    return v;
}

static CfVal cf_rel(void)
{
    CfVal v = cf_shift();
    while (!cf_failed && (token == TK_LT || token == TK_GT || token == TK_LEQ || token == TK_GEQ))
    {
        int op = token;
        CfVal r;
        int res;
        get_token();
        r = cf_shift();
        if (cf_failed)
            break;
        if (v.flt || r.flt)
        {
            long double a = cf_as_flt(v), b = cf_as_flt(r);
            res = op == TK_LT ? a < b : op == TK_GT ? a > b : op == TK_LEQ ? a <= b : a >= b;
        }
        else
        {
            long long a = v.i, b = r.i;
            res = op == TK_LT ? a < b : op == TK_GT ? a > b : op == TK_LEQ ? a <= b : a >= b;
        }
        v = cf_int(res);
    }
    return v;
}

static CfVal cf_eq(void)
{
    CfVal v = cf_rel();
    while (!cf_failed && (token == TK_EQ || token == TK_NEQ))
    {
        int op = token;
        CfVal r;
        int eq;
        get_token();
        r = cf_rel();
        if (cf_failed)
            break;
        if (v.flt || r.flt)
            eq = cf_as_flt(v) == cf_as_flt(r);
        else
            eq = v.i == r.i;
        v = cf_int(op == TK_EQ ? eq : !eq);
    }
    return v;
}

static CfVal cf_bitand(void)
{
    CfVal v = cf_eq();
    while (!cf_failed && token == TK_AND)
    {
        get_token();
        v = cf_int(cf_as_int(v) & cf_as_int(cf_eq()));
    }
    return v;
}

static CfVal cf_bitxor(void)
{
    CfVal v = cf_bitand();
    while (!cf_failed && token == TK_XOR)
    {
        get_token();
        v = cf_int(cf_as_int(v) ^ cf_as_int(cf_bitand()));
    }
    return v;
}

static CfVal cf_bitor(void)
{
    CfVal v = cf_bitxor();
    while (!cf_failed && token == TK_OR)
    {
        get_token();
        v = cf_int(cf_as_int(v) | cf_as_int(cf_bitxor()));
    }
    return v;
}

static CfVal cf_conditional(int comma_ok)
{
    CfVal v = cf_bitor();
    while (!cf_failed && (token == TK_AND_AND || token == TK_OR_OR))
    {
        int op = token;
        CfVal r;
        int a, b, res;
        get_token();
        r = cf_bitor();
        if (cf_failed)
            break;
        a = v.flt ? (v.f != 0) : (v.i != 0);
        b = r.flt ? (r.f != 0) : (r.i != 0);
        res = op == TK_AND_AND ? (a && b) : (a || b);
        v = cf_int(res);
    }
    if (!cf_failed && token == TK_QUESTION)
    {
        CfVal a, b;
        int cond = v.flt ? (v.f != 0) : (v.i != 0);
        get_token();
        a = cf_conditional(1);
        if (token != TK_COLON)
        {
            cf_failed = 1;
            return cf_int(0);
        }
        get_token();
        b = cf_conditional(0);
        if (a.flt || b.flt)
            v = cf_flt(cond ? cf_as_flt(a) : cf_as_flt(b));
        else
            v = cf_int(cond ? a.i : b.i);
    }
    if (!cf_failed && comma_ok)
    {
        while (token == TK_COMMA)
        {
            get_token();
            v = cf_conditional(0);
        }
    }
    return v;
}

static CfVal cf_expression(int comma_ok)
{
    return cf_conditional(comma_ok);
}

static int try_cf_const_expr(Type *target, long long *out)
{
    CfVal v;
    int bt = target->t & T_BTYPE;
    tok_capture_begin();
    cf_failed = 0;
    v = cf_expression(0);
    if (!cf_failed &&
        (token == TK_SEMICOLON || token == TK_COMMA || token == TK_END ||
         token == TK_CLOSEBR || token == TK_CLOSEPA || token == TK_COLON))
    {
        tok_capture_stop();
        if (bt == T_FLOAT)
        {
            float f = (float)cf_as_flt(v);
            unsigned int bits = 0;
            memcpy(&bits, &f, sizeof(f));
            *out = (long long)bits;
        }
        else if (bt == T_DOUBLE || bt == T_LDOUBLE)
        {
            double d = (double)cf_as_flt(v);
            unsigned long long bits = 0;
            memcpy(&bits, &d, sizeof(d));
            *out = (long long)bits;
        }
        else if (target->t & T_QBOOL)
        {
            *out = v.flt ? (v.f != 0) : (v.i != 0);
        }
        else
        {
            *out = cf_as_int(v);
        }
        return 1;
    }
    tok_capture_rewind();
    return 0;
}

static int try_const_expr(long long *out)
{
    long long v;
    tok_capture_begin();
    ce_failed = 0;
    v = ce_expression();
    if (!ce_failed &&
        (token == TK_SEMICOLON || token == TK_COMMA || token == TK_END ||
         token == TK_CLOSEBR || token == TK_CLOSEPA || token == TK_COLON))
    {
        tok_capture_stop();
        *out = v;
        return 1;
    }
    tok_capture_rewind();
    return 0;
}

static void skip_static_assert_message(void)
{
	if (token == TK_COMMA)
	{
		get_token();
		if (token == TK_CSTR || token >= TK_IDENT)
			get_token();
	}
}

static void static_assert_declaration(void)
{
	long long cond = 0;
	int evaluated = 0;

	get_token(); /* consume _Static_assert */
	skip(TK_OPENPA);
	tok_capture_begin();
	ce_failed = 0;
	cond = ce_expression();
	if (!ce_failed && (token == TK_COMMA || token == TK_CLOSEPA))
	{
		tok_capture_stop();
		evaluated = 1;
	}
	else
	{
		tok_capture_rewind();
	}
	if (evaluated)
	{
		if (!cond)
			error("_Static_assert 条件为假");
		skip_static_assert_message();
		skip(TK_CLOSEPA);
	}
	else
	{
		int depth = 1;
		while (token != TK_EOF && depth > 0)
		{
			if (token == TK_OPENPA)
				depth++;
			else if (token == TK_CLOSEPA)
			{
				depth--;
				if (depth == 0)
					break;
			}
			get_token();
		}
		skip(TK_CLOSEPA);
	}
	skip(TK_SEMICOLON);
}

static DeclNode *parse_decl_node(int allow_abstract, int *force_align);

static DeclNode *decl_node_new(int kind, DeclNode *child)
{
	DeclNode *n = (DeclNode *)mallocz(sizeof(DeclNode));
	n->kind = kind;
	n->child = child;
	return n;
}

static int decl_node_name(DeclNode *n)
{
	if (!n)
		return 0;
	if (n->kind == 0)
		return n->name;
	return decl_node_name(n->child);
}

static void apply_decl_node(DeclNode *node, Type *base, Type *out)
{
	Type b;
	Symbol *an;
	if (!node)
	{
		*out = *base;
		return;
	}
	switch (node->kind)
	{
	case 0:
		*out = *base;
		break;
	case 1:
		b = *base;
		mk_pointer(&b);
		b.t |= node->qual;
		apply_decl_node(node->child, &b, out);
		break;
	case 2:
		b = *base;
		an = sym_push(SC_ANOM, &b, 0, node->n);
		an->vla_dim = node->vla_dim;
		b.t = T_ARRAY | T_PTR;
		b.ref = an;
		apply_decl_node(node->child, &b, out);
		break;
	case 3:
		b = *base;
		an = sym_push(SC_ANOM, &b, node->func_call, 0);
		an->next = node->params;
		b.t = T_FUNC | (node->variadic ? T_QVARIADIC : 0);
		b.ref = an;
		apply_decl_node(node->child, &b, out);
		break;
	default:
		*out = *base;
		break;
	}
}

static int decl_token_starts_type(int t);

static void parse_param_list(Symbol **out_params, int *fc, int *out_variadic)
{
	Symbol *first = NULL, **plast = &first, *s;
	TkWord *bound_tw[128];
	Symbol *bound_prev[128];
	int nbound = 0;
	int bi;
	int is_variadic = 0;
	Type pt, result;
	DeclNode *dn;
	int n;

	get_token(); /* '(' */
	/* K&R old-style identifier list: f(a, b) ... */
	if (token >= TK_IDENT && !token_is_typedef(token) &&
	    !decl_token_starts_type(token))
	{
		while (token != TK_CLOSEPA && token != TK_EOF)
		{
			if (token < TK_IDENT)
				expect("形参名");
			n = token;
			get_token();
			s = sym_push(n | SC_PARAMS, &int_type, 0, 0);
			s->old_style = 1;
			*plast = s;
			plast = &s->next;
			if (token == TK_CLOSEPA)
				break;
			skip(TK_COMMA);
		}
		syntax_state = SNTX_DELAY;
		skip(TK_CLOSEPA);
		if (token == TK_BEGIN)
			syntax_state = SNTX_LF_HT;
		else
			syntax_state = SNTX_NUL;
		syntax_indent();
		*out_params = first;
		if (out_variadic)
			*out_variadic = 0;
		*fc = KW_CDECL;
		return;
	}
	while (token != TK_CLOSEPA && token != TK_EOF)
	{
		if (token == TK_ELLIPSIS)
		{
			*fc = KW_CDECL;
			is_variadic = 1;
			get_token();
			break;
		}
		if (!type_specifier(&pt))
			error("无效类型标识符");
		if ((pt.t & T_BTYPE) == T_VOID && token == TK_CLOSEPA)
			break;
		dn = parse_decl_node(1, NULL);
		n = decl_node_name(dn);
		{
			int pending_align = pt.align;
			pt.align = 0;
			apply_decl_node(dn, &pt, &result);
			if (dn && dn->attr_align > result.align)
				result.align = dn->attr_align;
			if (pending_align > result.align)
				result.align = pending_align;
		}
		pt = result;
		if (pt.t & T_ARRAY)
			pt.t &= ~T_ARRAY;
		if ((pt.t & T_BTYPE) == T_FUNC)
			mk_pointer(&pt);
		s = sym_push(n | SC_PARAMS, &pt, 0, 0);
		*plast = s;
		plast = &s->next;
		if (n >= TK_IDENT && nbound < 128)
		{
			TkWord *tw = (TkWord *)tktable.data[n];
			bound_tw[nbound] = tw;
			bound_prev[nbound] = tw->sym_identifier;
			s->prev_tok = tw->sym_identifier;
			tw->sym_identifier = s;
			nbound++;
		}
		if (token == TK_CLOSEPA)
			break;
		skip(TK_COMMA);
		if (token == TK_ELLIPSIS)
		{
			*fc = KW_CDECL;
			is_variadic = 1;
			get_token();
			break;
		}
	}
	syntax_state = SNTX_DELAY;
	skip(TK_CLOSEPA);
	for (bi = nbound - 1; bi >= 0; bi--)
		bound_tw[bi]->sym_identifier = bound_prev[bi];
	if (token == TK_BEGIN)
		syntax_state = SNTX_LF_HT;
	else
		syntax_state = SNTX_NUL;
	syntax_indent();
	*out_params = first;
	if (out_variadic)
		*out_variadic = is_variadic;
}

static int decl_token_starts_type(int t)
{
	if (t == KW_CONST || t == KW_VOLATILE || t == KW_RESTRICT ||
	    t == KW_INLINE || t == KW_NORETURN || t == KW_THREAD_LOCAL ||
	    t == KW_AUTO || t == KW_REGISTER || t == KW_ATOMIC ||
	    t == KW_SIGNED || t == KW_UNSIGNED || t == KW_LONG ||
	    t == KW_INT || t == KW_SHORT || t == KW_CHAR || t == KW_BOOL || t == KW_VOID ||
	    t == KW_FLOAT || t == KW_DOUBLE ||
	    t == KW_STRUCT || t == KW_UNION || t == KW_ENUM || t == KW_TYPEOF || t == KW_TYPEOF_ALT || t == KW_TYPEOF_ALT2)
		return 1;
	if (t >= TK_IDENT && token_is_typedef(t))
		return 1;
	return 0;
}

static int decl_peek_next_token(void)
{
	int nxt;
	tok_capture_begin();
	get_token();
	nxt = token;
	tok_capture_rewind();
	return nxt;
}

static DeclNode *parse_decl_node(int allow_abstract, int *force_align)
{
	DeclNode *node;
	int stars = 0, fc = KW_CDECL, name = 0, n, i;
	int star_qual[16];
	GnuAttr lead_attr = {0, 0};

	if (force_align)
		*force_align = 1;
	for (;;)
	{
		if (token == KW_ATTRIBUTE)
		{
			GnuAttr ga = {0, 0};
			parse_gnu_attributes(&ga);
			gnu_attr_merge(&lead_attr, &ga);
			continue;
		}
		if (token == TK_STAR)
		{
			int q = 0;
			if (stars < 16)
				star_qual[stars] = 0;
			stars++;
			get_token();
			while (token == KW_CONST || token == KW_VOLATILE || token == KW_RESTRICT)
			{
				if (token == KW_CONST) q |= T_QCONST;
				else if (token == KW_VOLATILE) q |= T_QVOLATILE;
				else q |= T_QRESTRICT;
				syntax_state = SNTX_SP;
				get_token();
			}
			if (stars <= 16)
				star_qual[stars - 1] = q;
			continue;
		}
		if (token == KW_CDECL || token == KW_STDCALL)
		{
			fc = token;
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_CONST || token == KW_VOLATILE || token == KW_RESTRICT)
		{
			syntax_state = SNTX_SP;
			get_token();
			continue;
		}
		if (token == KW_ALIGN)
		{
			int align = 1;
			get_token();
			skip(TK_OPENPA);
			if (token == TK_CINT)
			{
				align = tkvalue;
				get_token();
			}
			skip(TK_CLOSEPA);
			if (force_align && (align == 1 || align == 2 || align == 4))
				*force_align = align | ALIGN_SET;
			continue;
		}
		break;
	}

	if (token == TK_OPENPA &&
	    !(allow_abstract && (decl_peek_next_token() == TK_CLOSEPA ||
	                         decl_token_starts_type(decl_peek_next_token()))))
	{
		get_token();
		node = parse_decl_node(1, force_align);
		skip(TK_CLOSEPA);
	}
	else if (token >= TK_IDENT)
	{
		name = token;
		get_token();
		node = decl_node_new(0, NULL);
		node->name = name;
	}
	else if (allow_abstract)
	{
		node = decl_node_new(0, NULL);
		node->name = 0;
	}
	else
	{
		expect("标识符");
		node = decl_node_new(0, NULL);
	}

	while (token == TK_OPENBR || token == TK_OPENPA)
	{
		if (token == TK_OPENBR)
		{
			DeclNode *an;
			get_token();
			while (token == KW_CONST || token == KW_VOLATILE ||
			       token == KW_RESTRICT || token == KW_STATIC)
			{
				syntax_state = SNTX_SP;
				get_token();
			}
			n = -1;
			{
				void *vla_snap = NULL;
				if (token == TK_STAR)
				{
					get_token();
				}
				else if (token != TK_CLOSEBR)
				{
					long long cv;
					if (try_const_expr(&cv))
					{
						n = (int)cv;
					}
					else
					{
						/* VLA 维度：保留运行时长度表达式的词法快照，供 sizeof
						   和数组步长在运行时重新求值；同时执行一次原声明处的
						   维度表达式以保留其副作用。 */
						tok_capture_begin();
						expression();
						tok_capture_stop();
						vla_snap = tok_capture_save(tok_capture_count() - 1);
						operand_pop();
						n = 1;
					}
				}
				skip(TK_CLOSEBR);
				an = decl_node_new(2, node);
				an->n = n;
				an->vla_dim = vla_snap;
				node = an;
			}
		}
		else
		{
			DeclNode *fn;
			Symbol *params = NULL;
			int pfc = fc, pvariadic = 0;
			parse_param_list(&params, &pfc, &pvariadic);
			fn = decl_node_new(3, node);
			fn->params = params;
			fn->func_call = pfc;
			fn->variadic = pvariadic;
			node = fn;
			fc = KW_CDECL;
		}
	}

	for (i = stars - 1; i >= 0; i--)
	{
		DeclNode *pn = decl_node_new(1, node);
		pn->qual = (i < 16) ? star_qual[i] : 0;
		node = pn;
	}
	while (token == KW_ATTRIBUTE)
	{
		GnuAttr ga = {0, 0};
		parse_gnu_attributes(&ga);
		gnu_attr_merge(&lead_attr, &ga);
	}
	if (node)
	{
		node->attr_align = lead_attr.align;
		node->attr_packed = lead_attr.packed;
	}
	return node;
}

void declarator(Type *type, int *v, int *force_align)
{
	DeclNode *node;
	Type result;
	int pending_align = type->align;
	type->align = 0;
	node = parse_decl_node(0, force_align);
	apply_decl_node(node, type, &result);
	if (node && node->attr_align > result.align)
		result.align = node->attr_align;
	if (pending_align > result.align)
		result.align = pending_align;
	*type = result;
	if (v)
		*v = decl_node_name(node);
}

void abstract_declarator(Type *type)
{
	DeclNode *node;
	Type result;
	node = parse_decl_node(1, NULL);
	apply_decl_node(node, type, &result);
	if (node && node->attr_align > result.align)
		result.align = node->attr_align;
	*type = result;
}

/***********************************************************
 * 功能:	解析函数调用约定
 * fc(输出):调用约定
 *
 * <function_calling_convention>::=<KW_CDECL>|<KW_STDCALL>
 * 用于函数声明上，用在数据声明上忽略掉
 **********************************************************/
void function_calling_convention (int *fc)
{
	*fc = KW_CDECL;
	if(token == KW_CDECL || token == KW_STDCALL)
	{
		*fc = token;
		syntax_state = SNTX_SP;
		get_token();		
	}
}

/***********************************************************
 * 功能:				解析结构成员对齐
 * force_align(输出):	强制对齐粒度
 *
 * <struct_member_alignment>::=<KW_ALIGN><TK_OPENPA><TK_CINT><TK_CLOSEPA>
 **********************************************************/
void struct_member_alignment(int *force_align)
{
	int align = 1;
	if(token == KW_ALIGN)
	{
		get_token();
		skip(TK_OPENPA);
		if(token == TK_CINT)
		{
			 get_token();
			 align = tkvalue;
		}
		else
			expect("整数常量");
		skip(TK_CLOSEPA);
		if(align!=1 && align!=2 && align!=4)
		  align = 1;
	    align |= ALIGN_SET;	
		*force_align = align;
	}
	else
	  *force_align = 1;	
}

/***********************************************************
 * 功能:			解析直接声明符
 * type(输入,输出):	数据类型
 * v(输出):			单词编号	
 * func_call:		函数调用约定
 *
 * <direct_declarator>::=<IDENTIFIER><direct_declarator_postfix>
 **********************************************************/
void direct_declarator(Type *type,int *v,int func_call)
{
	if (token >= TK_IDENT) 
	{		 
		*v = token;
		get_token();
	} 
	else
	{
		expect("标识符");
	}
	direct_declarator_postfix(type,func_call);
}

/***********************************************************
 * 功能:			直接声明符后缀
 * type(输入,输出):	数据类型
 * func_call:		函数调用约定
 *
 * <direct_declarator_ postfix>::= {<TK_OPENBR><TK_CINT><TK_CLOSEBR>
 * 		|<TK_OPENBR><TK_CLOSEBR>
 *		|<TK_OPENPA><parameter_type_list><TK_CLOSEPA> 
 *		|<TK_OPENPA><TK_CLOSEPA>}
 **********************************************************/
void direct_declarator_postfix(Type *type,int func_call)
{
	int n;
    Symbol *s;

    if (token == TK_OPENPA) 
	{ 
		parameter_type_list(type,func_call);
	}
	else if (token == TK_OPENBR)
	{
		get_token();
		n = -1;
		if(token == TK_CINT)
		{
			get_token();
			n = tkvalue;
		}
		skip(TK_CLOSEBR);
		direct_declarator_postfix(type,func_call);
		s = sym_push(SC_ANOM, type, 0, n);
		type->t = T_ARRAY | T_PTR;
		type->ref = s;
	}
}

/***********************************************************
 * 功能:			解析形参类型表
 * type(输入,输出):	数据类型
 * func_call:		函数调用约定
 *
 * <parameter_type_list>::=<parameter_list>
 *        |<parameter_list><TK_COMMA><TK_ELLIPSIS>
 *
 *  <parameter_list>::=
 *		<parameter_declaration>{<TK_COMMA ><parameter_declaration>}
 **********************************************************/
void parameter_type_list(Type *type,int func_call)
{
	int n;
    int is_variadic = 0;
    Symbol **plast, *s, *first;
    Type pt;

	get_token();
	first = NULL;
	plast = &first;    
	
	while(token != TK_CLOSEPA)
	{
		if (!type_specifier(&pt)) 
		{
			error("无效类型标识符");
		}
		if ((pt.t & T_BTYPE) == T_VOID && token == TK_CLOSEPA)
			break;
		declarator(&pt, &n,NULL);
		s = sym_push(n | SC_PARAMS, &pt, 0, 0);
		*plast = s;
		plast = &s->next;
		if (token == TK_CLOSEPA)
			break;
		skip(TK_COMMA);
		if (token == TK_ELLIPSIS) 
		{
			func_call = KW_CDECL;
			is_variadic = 1;
			get_token();
			break;
		}
	}
	syntax_state = SNTX_DELAY;
	skip(TK_CLOSEPA);
	if(token == TK_BEGIN)			// 函数定义
		syntax_state = SNTX_LF_HT;
	else							// 函数声明
		syntax_state = SNTX_NUL;
	syntax_indent();
	
	// 此处将函数返回类型存储，然后指向参数，最后将type设为函数类型，引用的相关信息放在ref中
	s = sym_push(SC_ANOM, type, func_call, 0);
	s->next = first;
	type->t = T_FUNC | (is_variadic ? T_QVARIADIC : 0);
	type->ref = s;
}

/***********************************************************
 * 功能:	解析函数体
 * sym:		函数符号
 *
 * <funcbody>::=<compound_statement>
 **********************************************************/
static int peek_next_token(void)
{
	int nxt;
	tok_capture_begin();
	get_token();
	nxt = token;
	tok_capture_rewind();
	return nxt;
}

typedef struct FuncLabel
{
	int name;
	int defined;
	int offset;
	int chain;
	int has_addr_sym;
	Symbol addr_sym;
} FuncLabel;

typedef struct SwitchCase
{
	long long lo;
	long long hi;
	int is_range;
	int offset;
} SwitchCase;

typedef struct SwitchCtx
{
	int temp_addr;
	int break_chain;
	int default_off;
	int ncases;
	SwitchCase cases[256];
} SwitchCtx;

static FuncLabel func_labels[256];
static int func_label_count;
static SwitchCtx switch_stack[16];
static int switch_depth;

static void reset_func_labels(void)
{
	func_label_count = 0;
	switch_depth = 0;
}

static FuncLabel *find_or_add_label(int name)
{
	int i;
	for (i = 0; i < func_label_count; i++)
		if (func_labels[i].name == name)
			return &func_labels[i];
	if (func_label_count >= 256)
		error("标签数量过多");
	func_labels[func_label_count].name = name;
	func_labels[func_label_count].defined = 0;
	func_labels[func_label_count].offset = 0;
	func_labels[func_label_count].chain = 0;
	func_labels[func_label_count].has_addr_sym = 0;
	memset(&func_labels[func_label_count].addr_sym, 0,
	       sizeof(Symbol));
	return &func_labels[func_label_count++];
}

/* Create (or reuse) a local text symbol for the address of a GNU label.
 * The symbol starts at the label's current offset (0 if it is still
 * forward-referenced) and is refreshed when the label is defined. */
static Symbol *label_address_symbol(FuncLabel *l)
{
	static int label_sym_seq = 0;
	char uniq[192];
	const char *nm;
	if (l->has_addr_sym)
		return &l->addr_sym;
	nm = get_tkstr(l->name);
	if (!nm)
		nm = "label";
	snprintf(uniq, sizeof(uniq), "__scc_label_%d_%s",
	         ++label_sym_seq, nm);
	memset(&l->addr_sym, 0, sizeof(Symbol));
	l->addr_sym.v = tkword_insert(uniq)->tkcode;
	l->addr_sym.type = char_pointer_type;
	l->addr_sym.r = SC_GLOBAL | SC_SYM;
	l->addr_sym.c = 0;
	l->has_addr_sym = 1;
	coffsym_add_update(&l->addr_sym, l->defined ? l->offset : 0,
	                   sec_text->index, CST_NOTFUNC,
	                   IMAGE_SYM_CLASS_STATIC);
	return &l->addr_sym;
}

static void goto_statement(void)
{
	int name;
	FuncLabel *l;
	get_token();
	if (token == TK_STAR)
	{
		/* GNU computed goto: goto *expr; */
		get_token();
		expression();
		gen_jmp_indirect();
		skip(TK_SEMICOLON);
		return;
	}
	if (token < TK_IDENT)
		expect("标签名");
	name = token;
	get_token();
	skip(TK_SEMICOLON);
	l = find_or_add_label(name);
	if (l->defined)
		gen_jmpbackword(l->offset);
	else
		l->chain = gen_jmpforward(l->chain);
}

static void label_statement(int *bsym, int *csym)
{
	int name = token;
	FuncLabel *l;
	get_token(); /* name */
	skip(TK_COLON);
	l = find_or_add_label(name);
	l->defined = 1;
	l->offset = ind;
	if (l->has_addr_sym)
		coffsym_add_update(&l->addr_sym, ind, sec_text->index,
		                   CST_NOTFUNC, IMAGE_SYM_CLASS_STATIC);
	backpatch(l->chain, ind);
	l->chain = 0;
	statement(bsym, csym);
}

static long long parse_case_const(void)
{
	long long val;
	ce_failed = 0;
	val = ce_expression();
	if (ce_failed)
		error("case 常量表达式无效");
	return val;
}

static void case_statement(int *bsym, int *csym)
{
	SwitchCtx *ctx;
	long long lo, hi;
	int is_range = 0;
	get_token();
	lo = parse_case_const();
	hi = lo;
	if (token == TK_ELLIPSIS)
	{
		get_token();
		hi = parse_case_const();
		is_range = 1;
	}
	skip(TK_COLON);
	if (switch_depth <= 0)
		error("case 不在 switch 中");
	ctx = &switch_stack[switch_depth - 1];
	if (ctx->ncases < 256)
	{
		ctx->cases[ctx->ncases].lo = lo;
		ctx->cases[ctx->ncases].hi = hi;
		ctx->cases[ctx->ncases].is_range = is_range;
		ctx->cases[ctx->ncases].offset = ind;
		ctx->ncases++;
	}
	statement(bsym, csym);
}

static void default_statement(int *bsym, int *csym)
{
	SwitchCtx *ctx;
	get_token();
	skip(TK_COLON);
	if (switch_depth <= 0)
		error("default 不在 switch 中");
	ctx = &switch_stack[switch_depth - 1];
	ctx->default_off = ind;
	statement(bsym, csym);
}

static void switch_statement(int *bsym, int *csym)
{
	SwitchCtx *ctx;
	int addr, jdispatch, jbody_end, jfall = 0, i, jnot, jskip, endoff;
	Type it;

	get_token();
	skip(TK_OPENPA);
	expression();
	it = optop->type;
	{
		int bt = it.t & T_BTYPE;
		if (bt == T_INT || bt == T_LONG)
			it.t = bt | (it.t & (T_QLONGLONG | T_QUNSIGNED));
		else
			it = int_type;
	}
	allocate_storage(&it, SC_LOCAL, 0, 0, &addr);
	operand_push(&it, SC_LOCAL | SC_LVAL, addr);
	operand_swap();
	store0_1();
	operand_pop();
	jdispatch = gen_jmpforward(0);
	skip(TK_CLOSEPA);
	if (switch_depth >= 16)
		error("switch 嵌套过深");
	ctx = &switch_stack[switch_depth++];
	ctx->temp_addr = addr;
	ctx->break_chain = 0;
	ctx->default_off = -1;
	ctx->ncases = 0;
	statement(&ctx->break_chain, csym);
	switch_depth--;
	jbody_end = gen_jmpforward(0);
	backpatch(jdispatch, ind);
	for (i = 0; i < ctx->ncases; i++)
	{
		if (!ctx->cases[i].is_range)
		{
			operand_push(&it, SC_LOCAL | SC_LVAL, ctx->temp_addr);
			operand_push(&it, SC_GLOBAL, ctx->cases[i].lo);
			gen_op(TK_EQ);
			jnot = gen_jcc(0);
			gen_jmpbackword(ctx->cases[i].offset);
			backpatch(jnot, ind);
		}
		else
		{
			operand_push(&it, SC_LOCAL | SC_LVAL, ctx->temp_addr);
			operand_push(&it, SC_GLOBAL, ctx->cases[i].lo);
			gen_op(TK_GEQ);
			jskip = gen_jcc(0);
			operand_push(&it, SC_LOCAL | SC_LVAL, ctx->temp_addr);
			operand_push(&it, SC_GLOBAL, ctx->cases[i].hi);
			gen_op(TK_LEQ);
			jnot = gen_jcc(0);
			gen_jmpbackword(ctx->cases[i].offset);
			backpatch(jskip, ind);
			backpatch(jnot, ind);
		}
	}
	if (ctx->default_off >= 0)
		gen_jmpbackword(ctx->default_off);
	else
		jfall = gen_jmpforward(0);
	endoff = ind;
	backpatch(jbody_end, endoff);
	backpatch(ctx->break_chain, endoff);
	if (jfall)
		backpatch(jfall, endoff);
	(void)bsym;
}

static char current_function_name[512];
static int in_function_body;

void funcbody(Symbol *sym, int is_static)
{
	short fclass = IMAGE_SYM_CLASS_EXTERNAL;
#if defined(SCC_TARGET_ELF)
	if (is_static)
		fclass = IMAGE_SYM_CLASS_STATIC;
#else
	(void)is_static;
#endif
	const char *fn = get_tkstr(sym->v);
	if (fn)
	{
		strncpy(current_function_name, fn, sizeof(current_function_name) - 1);
		current_function_name[sizeof(current_function_name) - 1] = 0;
	}
	else
		current_function_name[0] = 0;
	in_function_body = 1;
	ind = sec_text->data_offset;
    coffsym_add_update(sym, ind, sec_text->index, CST_FUNC, fclass);
	/* 放一匿名符号在局部符号表中 */
    sym_direct_push(&local_sym_stack, SC_ANOM, &int_type, 0);
	reset_func_labels();
	gen_prolog(&sym->type);
    rsym = 0;
    compound_statement(NULL,NULL); 
	/* C99: falling off main returns 0; also clear return register for other non-void fallthrough */
	operand_push(&int_type, SC_GLOBAL, 0);
	load_1(REG_IRET, optop);
	operand_pop();
	backpatch(rsym,ind);
	gen_epilog();
	sec_text->data_offset = ind;
	sym_pop(&local_sym_stack, NULL); /* 清空局部符号栈*/
	in_function_body = 0;
}

/***********************************************************
 * 功能:	判断是否为类型区分符
 * v:		单词编号
 **********************************************************/
int is_type_specifier(int v)
{
	if (v >= TK_IDENT)
		return token_is_typedef(v);
	switch(v)
	{
	case KW_CHAR:		
	case KW_BOOL:
	case KW_SHORT: 
	case KW_INT:		
	case KW_VOID:		
	case KW_STRUCT:
	case KW_UNION:
	case KW_ENUM:
	case KW_SIGNED:
	case KW_UNSIGNED:
	case KW_LONG:
	case KW_FLOAT:
	case KW_DOUBLE:
	case KW_TYPEDEF:
	case KW_STATIC:
	case KW_EXTERN:
	case KW_CONST:
	case KW_VOLATILE:
	case KW_RESTRICT:
	case KW_STATIC_ASSERT:
	case KW_TYPEOF:
	case KW_TYPEOF_ALT:
	case KW_TYPEOF_ALT2:
	case KW_INLINE:
	case KW_NORETURN:
	case KW_THREAD_LOCAL:
	case KW_AUTO:
	case KW_REGISTER:
	case KW_ALIGNAS:
	case KW_ATOMIC:
	case KW_ATTRIBUTE:
		return 1;
	default:
		break;
	}
	return 0;
}

/***********************************************************
 * 功能:	解析语句
 * bsym:	break跳转位置
 * csym:	continue跳转位置
 *
 * <statement >::=<compound_statement> 
 *		|<if_statement> 
 *		| <return_statement> 
 *		| <break_statement> 
 *		| <continue_statement> 
 *		| <for_statement> 
 *		| <expression_statement>
 **********************************************************/
void statement(int *bsym, int *csym)
{
	if (token >= KW_SCC_PACK_0 && token <= KW_SCC_PACK_16) {
		scc_pack_marker();
		return;
	}
	switch(token)
	{
	case TK_BEGIN:
		compound_statement(bsym, csym);
		break;
	case KW_IF:
		if_statement(bsym, csym);
		break;
	case KW_RETURN:
		return_statement();
		break;
	case KW_BREAK:
		break_statement(bsym);
		break;
	case KW_CONTINUE:
		continue_statement(csym);
		break;
	case KW_FOR:
		for_statement(bsym,csym);
		break;
	case KW_WHILE:
		while_statement(bsym,csym);
		break;
	case KW_DO:
		do_statement(bsym,csym);
		break;
	case KW_GOTO:
		goto_statement();
		break;
	case KW_SWITCH:
		switch_statement(bsym,csym);
		break;
	case KW_CASE:
		case_statement(bsym,csym);
		break;
	case KW_DEFAULT:
		default_statement(bsym,csym);
		break;
	default:
		if (token == KW_ATTRIBUTE)
		{
			GnuAttr ga = {0, 0};
			parse_gnu_attributes(&ga);
			if (token == TK_SEMICOLON)
				get_token();
			else
				expression_statement();
		}
		else if (token >= TK_IDENT && peek_next_token() == TK_COLON)
			label_statement(bsym, csym);
		else
			expression_statement();
		break;
	}	
}

/***********************************************************
 * 功能:	解析复合语句
 * bsym:	break跳转位置
 * csym:	continue跳转位置
 * 
 * <compound_statement>::=<TK_BEGIN>{<declaration>}{<statement>}<TK_END>
 **********************************************************/
void compound_statement(int *bsym, int *csym)
{ 	
	Symbol *s;
	s = (Symbol*)stack_get_top(&local_sym_stack);
	syntax_state = SNTX_LF_HT;
	syntax_level++;						// 复合语句，缩进增加一级
	
	get_token();
	while (token != TK_END) 
	{		
		/* 标签与 typedef 名称属于独立命名空间，`typedef int foo; foo:;` 必须按标签解析 */
		if (token >= TK_IDENT && peek_next_token() == TK_COLON)
			statement(bsym, csym);
		else if (is_type_specifier(token))
			external_declaration(SC_LOCAL);
		else
			statement(bsym, csym);
	}		
	sym_pop(&local_sym_stack, s);
	syntax_state = SNTX_LF_HT;
	get_token();	
}

static int token_starts_statement(void)
{
	switch (token)
	{
	case TK_BEGIN:
	case KW_IF:
	case KW_RETURN:
	case KW_BREAK:
	case KW_CONTINUE:
	case KW_FOR:
	case KW_WHILE:
	case KW_DO:
	case KW_GOTO:
	case KW_SWITCH:
	case KW_CASE:
	case KW_DEFAULT:
		return 1;
	default:
		return 0;
	}
}

/* GNU statement expression: ({ ... })
 * The value of the last expression statement is left on optop. */
static void statement_expression(void)
{
	Symbol *s;
	int has_value = 0;
	s = (Symbol*)stack_get_top(&local_sym_stack);
	syntax_state = SNTX_LF_HT;
	syntax_level++;
	get_token(); /* consume '{' */
	while (token != TK_END && token != TK_EOF)
	{
		if (!(token >= TK_IDENT && peek_next_token() == TK_COLON) && is_type_specifier(token))
		{
			external_declaration(SC_LOCAL);
			continue;
		}
		if (token == TK_SEMICOLON)
		{
			get_token();
			continue;
		}
		if (!token_starts_statement() &&
		    !(token >= TK_IDENT && peek_next_token() == TK_COLON))
		{
			expression();
			if (token == TK_SEMICOLON && peek_next_token() == TK_END)
			{
				get_token(); /* consume ';' */
				has_value = 1;
				break;
			}
			operand_pop();
			if (token == TK_SEMICOLON)
				get_token();
			else
				skip(TK_SEMICOLON);
			continue;
		}
		statement(NULL, NULL);
	}
	if (!has_value)
		operand_push(&int_type, SC_GLOBAL, 0);
	sym_pop(&local_sym_stack, s);
	syntax_state = SNTX_LF_HT;
	if (token == TK_END)
		get_token();
	else
		skip(TK_END);
}

/***********************************************************
 * 功能:	解析if语句
 * bsym:	break跳转位置
 * csym:	continue跳转位置
 *
 * <if_statement>::=<KW_IF><TK_OPENPA><expression>
 *	<TK_CLOSEPA><statement>[<KW_ELSE><statement>]
 **********************************************************/
void if_statement(int *bsym, int *csym)
{
	int a, b;
	syntax_state = SNTX_SP;
	get_token();
	skip(TK_OPENPA);
	expression();
	syntax_state = SNTX_LF_HT;		
	skip(TK_CLOSEPA);
	a = gen_jcc(0);
	statement(bsym, csym);		
	if (token == KW_ELSE) 
	{
		syntax_state = SNTX_LF_HT;
		get_token();
		b = gen_jmpforward(0);
		backpatch(a,ind);
		statement(bsym, csym);
		backpatch(b,ind); /* 反填else跳转 */
	}
	else
		backpatch(a,ind);
}

/***********************************************************
 * 功能:	解析for语句
 * bsym:	break跳转位置
 * csym:	continue跳转位置
 * 
 * <for_statement>::=<KW_FOR><TK_OPENPA><expression_statement>
 *	<expression_statement><expression><TK_CLOSEPA><statement>
 **********************************************************/
void for_statement(int *bsym, int *csym)
{
	int a, b, c, d, e;
	Symbol *s = (Symbol *)stack_get_top(&local_sym_stack);
	get_token();
	skip(TK_OPENPA);
	if (token != TK_SEMICOLON)
	{
		if (is_type_specifier(token))
		{
			external_declaration(SC_LOCAL);
		}
		else
		{
			expression();
			operand_pop();
			skip(TK_SEMICOLON);
		}
	}
	else
		skip(TK_SEMICOLON);
	d = ind;
	c = ind;
	a = 0;
	b = 0;
	if (token != TK_SEMICOLON) 
	{
		expression();
		a = gen_jcc(0);
	}
	skip(TK_SEMICOLON);
	if (token != TK_CLOSEPA) 
	{
		e = gen_jmpforward(0);
		c = ind;
		expression();
		operand_pop();
		gen_jmpbackword(d);
		backpatch(e,ind);
	}
	syntax_state = SNTX_LF_HT;
	skip(TK_CLOSEPA);
	statement(&a, &b);//只有此处用到break,及continue,一个循环中可能有多个break,或多个continue,故需要拉链以备反填
	gen_jmpbackword(c);
	backpatch(a,ind);
	backpatch(b, c);
	sym_pop(&local_sym_stack, s);
}


void while_statement(int *bsym, int *csym)
{
	int a, b, c;
	syntax_state = SNTX_SP;
	get_token();
	skip(TK_OPENPA);
	c = ind;
	expression();
	syntax_state = SNTX_LF_HT;
	skip(TK_CLOSEPA);
	a = gen_jcc(0);
	b = 0;
	statement(&a, &b);
	gen_jmpbackword(c);
	backpatch(a, ind);
	backpatch(b, c);
	(void)bsym;
	(void)csym;
}

void do_statement(int *bsym, int *csym)
{
	int brk = 0, cont = 0;
	int c, cond, exitj;
	int saved;
	syntax_state = SNTX_SP;
	get_token();
	c = ind;
	statement(&brk, &cont);
	backpatch(cont, ind);
	cond = ind;
	syntax_state = SNTX_SP;
	skip(KW_WHILE);
	skip(TK_OPENPA);
	expression();
	syntax_state = SNTX_LF_HT;
	skip(TK_CLOSEPA);
	skip(TK_SEMICOLON);
	exitj = gen_jcc(0);
	gen_jmpbackword(c);
	backpatch(exitj, ind);
	backpatch(brk, ind);
	(void)cond;
	(void)saved;
	(void)bsym;
	(void)csym;
}

/***********************************************************
 * 功能:	解析continue语句
 * csym:	continue跳转位置
 * 
 * <continue_statement>::=<KW_CONTINUE><TK_SEMICOLON>
 **********************************************************/
void continue_statement(int *csym)
{
	if (!csym)
		error("此处不能用continue");
	*csym = gen_jmpforward(*csym);
	get_token();
	syntax_state = SNTX_LF_HT;
	skip(TK_SEMICOLON);	
}

/***********************************************************
 * 功能:	解析break语句
 * bsym:	break跳转位置
 * 
 * <break_statement>::=<KW_BREAK><TK_SEMICOLON>
 **********************************************************/
void break_statement(int *bsym)
{
	if (!bsym)
		error("此处不能用break");
	*bsym = gen_jmpforward(*bsym);
	get_token();
	syntax_state = SNTX_LF_HT;
	skip(TK_SEMICOLON);	
}
/***********************************************************
 * 功能:	解析return语句
 *  
 * <return_statement>::=<KW_RETURN><TK_SEMICOLON>
 *			|<KW_RETURN><expression><TK_SEMICOLON>
 **********************************************************/
void return_statement()
{
	syntax_state = SNTX_DELAY;
	get_token();
	if(token == TK_SEMICOLON)	// 适用于 return;
		syntax_state = SNTX_NUL;
	else						// 适用于 return <expression>;
		syntax_state = SNTX_SP;
	syntax_indent();
	
	if (token != TK_SEMICOLON) 
	{
		expression();
		load_1(REG_IRET,optop);
		operand_pop();
	}
	syntax_state = SNTX_LF_HT;
	skip(TK_SEMICOLON);		
	rsym = gen_jmpforward(rsym);
}

/***********************************************************
 * 功能:	解析表达式语句
 *  
 * <expression_statement>::= <TK_SEMICOLON>|<expression><TK_SEMICOLON> 
 **********************************************************/
void expression_statement()
{	
	if (token != TK_SEMICOLON) 
	{
		expression();
		operand_pop();
	}
	syntax_state = SNTX_LF_HT;
	skip(TK_SEMICOLON);
}

/***********************************************************
 * 功能:	解析表达式
 * 
 * <expression>::=<assignment_expression>{<TK_COMMA><assignment_expression>}
 **********************************************************/
static void cond_decay_type(Type *in, Type *out);

void expression()
{
    int after_comma = 0;
    while (1) 
	{
        assignment_expression();
        if (after_comma &&
            ((optop->type.t & T_ARRAY) ||
             ((optop->type.t & T_BTYPE) == T_FUNC))) {
            Type decayed;
            cond_decay_type(&optop->type, &decayed);
            optop->type = decayed;
        }
        if (token != TK_COMMA)
            break;
        operand_pop();
        get_token();
        after_comma = 1;
    }
}


/***********************************************************
 * 条件运算符 ?: 的分支类型合并：数组退化为指针，
 * 整数分支按位域宽度/整型提升后做常规算术转换，
 * 含浮点的分支按精度提升。
 **********************************************************/
static int cond_is_arith(const Type *t)
{
	int bt = t->t & T_BTYPE;
	return bt == T_INT || bt == T_CHAR || bt == T_SHORT || bt == T_LONG ||
	       bt == T_FLOAT || bt == T_DOUBLE || bt == T_LDOUBLE;
}

static void cond_promote_int(const Type *t, int bit_width, int *width, int *is_unsigned)
{
	int bt = t->t & T_BTYPE;
	if (bit_width > 0) {
		if (bit_width < 32) {
			*width = 4;
			*is_unsigned = 0;
		} else if (bit_width == 32) {
			*width = 4;
			*is_unsigned = 1;
		} else {
			*width = 8;
			*is_unsigned = (t->t & T_QUNSIGNED) ? 1 : 0;
		}
		return;
	}
	if (bt == T_CHAR || bt == T_SHORT) {
		*width = 4;
		*is_unsigned = 0;
	} else if (bt == T_LONG || (t->t & T_QLONGLONG)) {
		*width = 8;
		*is_unsigned = (t->t & T_QUNSIGNED) ? 1 : 0;
	} else {
		*width = 4;
		*is_unsigned = (bt == T_INT && (t->t & T_QUNSIGNED)) ? 1 : 0;
	}
}

static void cond_decay_type(Type *in, Type *out)
{
	Type src = *in;
	*out = src;
	if ((src.t & T_BTYPE) == T_FUNC) {
		Symbol *tmp = sym_push(SC_ANOM, &src, 0, 0);
		out->t = T_PTR;
		out->ref = tmp;
		return;
	}
	if (out->t & T_ARRAY) {
		out->t = T_PTR;
		if (!out->ref) {
			mk_pointer(out);
		} else {
			Type p;
			p.t = T_PTR;
			p.ref = out->ref;
			/* 数组符号的 ref 是元素类型，直接复用即可 */
			*out = p;
		}
	}
}

static int cond_pt_qual(const Type *p)
{
	if (!p->ref)
		return 0;
	return p->ref->type.t & (T_QCONST | T_QVOLATILE | T_QRESTRICT);
}

static int cond_pt_is_void(const Type *p)
{
	return !p->ref || (p->ref->type.t & T_BTYPE) == T_VOID;
}

static int cond_pt_incomplete_array(const Type *p)
{
	if (!p->ref)
		return 0;
	return (p->ref->type.t & T_ARRAY) && p->ref->type.ref &&
	       p->ref->type.ref->c < 0;
}

static void cond_make_pointer_type(const Type *base, const Type *other, Type *out)
{
	Type pt;
	Symbol *sym;
	if (base->ref)
		pt = base->ref->type;
	else {
		pt.t = T_VOID;
		pt.ref = NULL;
		pt.align = 0;
	}
	pt.t |= cond_pt_qual(other);
	sym = sym_push(SC_ANOM, &pt, 0, 0);
	out->t = T_PTR;
	out->ref = sym;
	out->align = 0;
}

static void cond_common_type(Type *in1, int bw1, int null1,
                             Type *in2, int bw2, int null2, Type *out)
{
	Type a, b;
	int ba, bb;
	cond_decay_type(in1, &a);
	cond_decay_type(in2, &b);
	ba = a.t & T_BTYPE;
	bb = b.t & T_BTYPE;
	if (ba == T_VOID || bb == T_VOID) {
		out->t = T_VOID;
		out->ref = NULL;
		return;
	}
	if (cond_is_arith(&a) && cond_is_arith(&b)) {
		if (ba == T_LDOUBLE || bb == T_LDOUBLE) {
			out->t = T_LDOUBLE;
			out->ref = NULL;
		} else if (ba == T_DOUBLE || bb == T_DOUBLE) {
			out->t = T_DOUBLE;
			out->ref = NULL;
		} else if (ba == T_FLOAT || bb == T_FLOAT) {
			out->t = T_FLOAT;
			out->ref = NULL;
		} else {
			int w1, w2, u1, u2, w, u;
			cond_promote_int(&a, bw1, &w1, &u1);
			cond_promote_int(&b, bw2, &w2, &u2);
			if (w1 > w2) { w = w1; u = u1; }
			else if (w2 > w1) { w = w2; u = u2; }
			else { w = w1; u = u1 || u2; }
			out->t = (w == 8 ? T_LONG : T_INT) | (u ? T_QUNSIGNED : 0);
			out->ref = NULL;
		}
		return;
	}
	if (ba == T_FUNC || bb == T_FUNC) {
		/* 函数指示符与 void* 混合时保留函数类型，保持 GNU 条件调用可用。 */
		*out = (ba == T_FUNC) ? a : b;
		return;
	}
	if (ba == T_PTR || bb == T_PTR) {
		if (ba == T_PTR && bb == T_PTR) {
			int av = cond_pt_is_void(&a);
			int bv = cond_pt_is_void(&b);
			if (av && !bv) {
				/* A plain (void*)0 null pointer constant yields the object pointer. */
				if (null1)
					cond_make_pointer_type(&b, &a, out);
				else
					cond_make_pointer_type(&a, &b, out);
			} else if (bv && !av) {
				if (null2)
					cond_make_pointer_type(&a, &b, out);
				else
					cond_make_pointer_type(&b, &a, out);
			} else if (!av && !bv &&
			           cond_pt_incomplete_array(&a) != cond_pt_incomplete_array(&b)) {
				/* Composite pointer type completes an incomplete array pointee. */
				if (cond_pt_incomplete_array(&a))
					cond_make_pointer_type(&b, &a, out);
				else
					cond_make_pointer_type(&a, &b, out);
			} else {
				cond_make_pointer_type(&a, &b, out);
			}
		} else {
			*out = (ba == T_PTR) ? a : b;
		}
		return;
	}
	*out = a;
}

static int cond_operand_is_null_const(Type *t, int bw, Operand *op)
{
	int bt = t->t & T_BTYPE;
	if (bt == T_PTR && bw == -1)
		return 1;
	if (bt != T_PTR && bt != T_FUNC && !(t->t & T_ARRAY) && op &&
	    (op->r & (SC_VALMASK | SC_LVAL | SC_SYM)) == SC_GLOBAL &&
	    op->value == 0)
		return 1;
	return 0;
}

/***********************************************************
 * 功能:	解析条件运算符表达式
 *
 * <conditional_expression>::=<logical_or_expression>
 *   [<TK_QUESTION><expression><TK_COLON><conditional_expression>]
 **********************************************************/
void conditional_expression()
{
    Type t1, t2, result, t0;
    int jfalse, jend, jtrue, addr1, addr, addr0;
    int bw1, bw2, bw0, null1 = 0, null2 = 0, null0;
    logical_or_expression();
    if (token != TK_QUESTION)
        return;
    /* 保存条件值：GNU 省略中间操作数 `a ?: b` 需要复用该值。 */
    null0 = cond_operand_is_null_const(&optop->type, optop->bit_width, optop);
    t0 = optop->type;
    bw0 = optop->bit_width;
    if (bw0 < 0) bw0 = 0;
    cond_decay_type(&t0, &t0);
    allocate_storage(&t0, SC_LOCAL, 0, 0, &addr0);
    operand_push(&t0, SC_LOCAL | SC_LVAL, addr0);
    operand_swap();
    store0_1();
    operand_pop();
    operand_push(&t0, SC_LOCAL | SC_LVAL, addr0);
    jfalse = gen_jcc(0);
    get_token();
    if (token == TK_COLON) {
        t1 = t0;
        bw1 = bw0;
        null1 = null0;
        addr1 = addr0;
    } else {
        expression();
        null1 = cond_operand_is_null_const(&optop->type, optop->bit_width, optop);
        t1 = optop->type;
        bw1 = optop->bit_width;
        if (bw1 < 0) bw1 = 0;
        cond_decay_type(&t1, &t1);
        allocate_storage(&t1, SC_LOCAL, 0, 0, &addr1);
        operand_push(&t1, SC_LOCAL | SC_LVAL, addr1);
        operand_swap();
        store0_1();
        operand_pop();
    }
    jtrue = gen_jmpforward(0);
    backpatch(jfalse, ind);
    skip(TK_COLON);
    conditional_expression();
    null2 = cond_operand_is_null_const(&optop->type, optop->bit_width, optop);
    t2 = optop->type;
    bw2 = optop->bit_width;
    if (bw2 < 0) bw2 = 0;
    cond_common_type(&t1, bw1, null1, &t2, bw2, null2, &result);
    gen_cast(&result);
    allocate_storage(&result, SC_LOCAL, 0, 0, &addr);
    operand_push(&result, SC_LOCAL | SC_LVAL, addr);
    operand_swap();
    store0_1();
    operand_pop();
    jend = gen_jmpforward(0);
    backpatch(jtrue, ind);
    operand_push(&t1, SC_LOCAL | SC_LVAL, addr1);
    gen_cast(&result);
    operand_push(&result, SC_LOCAL | SC_LVAL, addr);
    operand_swap();
    store0_1();
    operand_pop();
    backpatch(jend, ind);
    operand_push(&result, SC_LOCAL | SC_LVAL, addr);
}

/***********************************************************
 * 功能:	解析赋值表达式
 *
 * <assignment_expression>::= <equality_expression>
 *		|<unary_expression><TK_ASSIGN> <equality_expression> 
 **********************************************************/
//这里有左递归，可以提取公因子
void assignment_expression()
{
    int base_op = -1;
    conditional_expression();
    switch (token)
    {
    case TK_ADDEQ: base_op = TK_PLUS; break;
    case TK_SUBEQ: base_op = TK_MINUS; break;
    case TK_MULEQ: base_op = TK_STAR; break;
    case TK_DIVEQ: base_op = TK_DIVIDE; break;
    case TK_MODEQ: base_op = TK_MOD; break;
    case TK_ANDEQ: base_op = TK_AND; break;
    case TK_OREQ:  base_op = TK_OR; break;
    case TK_XOREQ: base_op = TK_XOR; break;
    case TK_SHLEQ: base_op = TK_SHL; break;
    case TK_SHREQ: base_op = TK_SHR; break;
    default: break;
    }
    if (token == TK_ASSIGN) 
	{
        check_lvalue();
        get_token();
        assignment_expression();
        store0_1();
    }
    else if (base_op >= 0)
    {
        check_lvalue();
        gen_push_lvalue_value();
        get_token();
        assignment_expression();
        gen_op(base_op);
        store0_1();
    }
}

/***********************************************************
 * 功能:	解析相等类表达式
 *
 * < equality_expression >::=<relational_expression>
 *		{<TK_EQ> <relational_expression>
 *		|<TK_NEQ><relational_expression>}
 **********************************************************/
static void short_circuit_op(int is_or)
{
    int addr, jskip, jend;
    Type it = int_type;
    /* current lhs on optop: normalize to 0/1 */
    operand_push(&it, SC_GLOBAL, 0);
    gen_op(TK_NEQ);
    allocate_storage(&it, SC_LOCAL, 0, 0, &addr);
    if (is_or) {
        /* jump to true-result when lhs != 0: invert then gen_jcc */
        operand_push(&it, SC_GLOBAL, 0);
        gen_op(TK_EQ);
        jskip = gen_jcc(0);
        get_token();
        logical_and_expression();
        operand_push(&it, SC_GLOBAL, 0);
        gen_op(TK_NEQ);
        operand_push(&it, SC_LOCAL | SC_LVAL, addr);
        operand_swap();
        store0_1();
        operand_pop();
        jend = gen_jmpforward(0);
        backpatch(jskip, ind);
        operand_push(&it, SC_GLOBAL, 1);
        operand_push(&it, SC_LOCAL | SC_LVAL, addr);
        operand_swap();
        store0_1();
        operand_pop();
        backpatch(jend, ind);
    } else {
        jskip = gen_jcc(0);
        get_token();
        bitwise_or_expression();
        operand_push(&it, SC_GLOBAL, 0);
        gen_op(TK_NEQ);
        operand_push(&it, SC_LOCAL | SC_LVAL, addr);
        operand_swap();
        store0_1();
        operand_pop();
        jend = gen_jmpforward(0);
        backpatch(jskip, ind);
        operand_push(&it, SC_GLOBAL, 0);
        operand_push(&it, SC_LOCAL | SC_LVAL, addr);
        operand_swap();
        store0_1();
        operand_pop();
        backpatch(jend, ind);
    }
    operand_push(&it, SC_LOCAL | SC_LVAL, addr);
}

void logical_or_expression()
{
    logical_and_expression();
    while (token == TK_OR_OR)
    {
        short_circuit_op(1);
    }
}

void logical_and_expression()
{
    bitwise_or_expression();
    while (token == TK_AND_AND)
    {
        short_circuit_op(0);
    }
}

void bitwise_or_expression()
{
    int t;
    bitwise_xor_expression();
    while (token == TK_OR)
    {
        t = token;
        get_token();
        bitwise_xor_expression();
        gen_op(t);
    }
}

void bitwise_xor_expression()
{
    int t;
    bitwise_and_expression();
    while (token == TK_XOR)
    {
        t = token;
        get_token();
        bitwise_and_expression();
        gen_op(t);
    }
}

void bitwise_and_expression()
{
    int t;
    equality_expression();
    while (token == TK_AND)
    {
        t = token;
        get_token();
        equality_expression();
        gen_op(t);
    }
}

void equality_expression()
{


    int t;
    relational_expression();
    while (token == TK_EQ || token == TK_NEQ) 
	{
        t = token;
        get_token();
        relational_expression();
        gen_op(t);
    }
}

/***********************************************************
 * 功能:	解析关系表达式
 *
 * <relational_expression>::=<additive_expression>{
 *		<TK_LT><additive_expression> 
 *		|<TK_GT><additive_expression> 
 *		|<TK_LEQ><additive_expression> 
 *		|<TK_GEQ><additive_expression>}
 **********************************************************/
void relational_expression()
{
    int t;
    shift_expression();
    while ((token == TK_LT || token == TK_LEQ) ||
           token == TK_GT || token == TK_GEQ) 
	{
        t = token;
        get_token();
        shift_expression();
        gen_op(t);
    }
}

void shift_expression()
{
    int t;
    additive_expression();
    while (token == TK_SHL || token == TK_SHR)
	{
        t = token;
        get_token();
        additive_expression();
        gen_op(t);
    }
}

/***********************************************************
 * 功能:	解析加减类表达式
 *
 * <additive_expression>::=< multiplicative_expression> 
 *		{<TK_PLUS> <multiplicative_expression>
 *		<TK_MINUS>< multiplicative_expression>}
 **********************************************************/
void additive_expression()
{
    int t;
    multiplicative_expression();
    while (token == TK_PLUS || token == TK_MINUS)
	{
        t = token;
        get_token();
        multiplicative_expression();
        gen_op(t);
    }
}

/***********************************************************
 * 功能:	解析乘除类表达式
 *
 * <multiplicative_expression>::=<unary_expression>
 *		{<TK_STAR>  < unary_expression >
 *		|<TK_DIVIDE>< unary_expression > 
 *		|<TK_MOD>  < unary_expression >}
 **********************************************************/
void multiplicative_expression()
{
    int t;
    unary_expression();
    while (token == TK_STAR || token == TK_DIVIDE || token == TK_MOD) 
	{
        t = token;
        get_token();
        unary_expression();
        gen_op(t);
    }
}

/***********************************************************
 * 功能:	解析一元表达式
 *
 * <unary_expression>::= <postfix_expression> 
 *			|<TK_AND><unary_expression> 
 *			|<TK_STAR><unary_expression> 
 *			|<TK_PLUS><unary_expression> 
 *			|<TK_MINUS><unary_expression> 
 *			|<KW_SIZEOF><TK_OPENPA><type_specifier><TK_ CLOSEPA> 
 **********************************************************/
void unary_expression()
{
    switch(token) 
	{
	case TK_AND_AND:
		/* GNU label address: &&label. */
		get_token();
		if (token < TK_IDENT)
			expect("标签名");
		{
			FuncLabel *l = find_or_add_label(token);
			Symbol *ls = label_address_symbol(l);
			get_token();
			operand_push(&char_pointer_type, SC_GLOBAL | SC_SYM, 0);
			optop->sym = ls;
		}
		break;
   	case TK_AND:
        get_token();
        unary_expression();
		if ((optop->type.t & T_BTYPE) != T_FUNC &&
            !(optop->type.t & T_ARRAY))
		    cancel_lvalue();
		mk_pointer(&optop->type);        
        break;
	case TK_STAR:
        get_token();
		unary_expression();
        indirection();
        break;
	case TK_PLUS:
        get_token();       
        unary_expression();
        break;
	case TK_MINUS:
        get_token();
        operand_push(&int_type, SC_GLOBAL, 0);
        unary_expression();
        gen_op(TK_MINUS);
        break;
	case TK_NOT:
        get_token();
        unary_expression();
        operand_push(&int_type, SC_GLOBAL, 0);
        gen_op(TK_EQ);
        break;
	case TK_TILDE:
        get_token();
        unary_expression();
        operand_push(&int_type, SC_GLOBAL, -1);
        gen_op(TK_XOR);
        break;
	case TK_INC:
        get_token();
        unary_expression();
        check_lvalue();
        gen_incdec_lvalue(1, 0);
        break;
	case TK_DEC:
        get_token();
        unary_expression();
        check_lvalue();
        gen_incdec_lvalue(-1, 0);
        break;
    case KW_SIZEOF:
		sizeof_expression();
        break;
	case KW_ALIGNOF:
		alignof_expression();
		break;
	default:
		postfix_expression();
		break;
	}

}

/* 将类型尺寸作为操作数压栈；若数组链包含 VLA 维度，则按快照
 * 重新解析维度表达式并在运行时计算乘积（结果类型为 size_t）。 */
static void push_type_size_value(Type *t)
{
	int align, size;
	Type size_type = int_type;
	if (!scc_type_has_vla(t))
	{
		size = type_size(t, &align);
		size_type.t = T_LONG | T_QUNSIGNED;
		operand_push(&size_type, SC_GLOBAL, size);
		return;
	}
	if (t->t & T_ARRAY)
	{
		push_type_size_value(&t->ref->type);
		if (t->ref->vla_dim)
		{
			tok_snap_replay_delimited(t->ref->vla_dim, TK_SEMICOLON);
			expression();
			tok_snap_finish_delimited();
			gen_op(TK_STAR);
		}
		else
		{
			int cnt = t->ref->c;
			if (cnt < 0)
				cnt = 1;
			operand_push(&int_type, SC_GLOBAL, cnt);
			gen_op(TK_STAR);
		}
		size_type.t = T_LONG | T_QUNSIGNED;
		gen_cast(&size_type);
		return;
	}
	size = type_size(t, &align);
	size_type.t = T_LONG | T_QUNSIGNED;
	operand_push(&size_type, SC_GLOBAL, size);
}

void scc_push_type_size_operand(Type *t)
{
	push_type_size_value(t);
}

/***********************************************************
 * 功能:	解析sizeof表达式
 *
 * <sizeof_expression>::= 
 *		<KW_SIZEOF><TK_OPENPA><type_specifier><TK_ CLOSEPA>
 **********************************************************/
void sizeof_expression()
{
	int align, size;
	Type type;
	int is_type = 0;

	get_token();
	if (token == TK_OPENPA)
	{
		get_token();
		if (is_type_specifier(token) || token == KW_TYPEDEF || token == KW_CONST ||
		    token == KW_VOLATILE || token == KW_RESTRICT || token == KW_SIGNED ||
		    token == KW_UNSIGNED || token == KW_LONG)
		{
			type_specifier(&type);
			if (token != TK_CLOSEPA)
				abstract_declarator(&type);
			skip(TK_CLOSEPA);
			is_type = 1;
		}
		else
		{
			UnevalMark mark;
			uneval_expr_begin(&mark);
			expression();
			type = optop->type;
			operand_pop();
			uneval_expr_end(&mark);
			skip(TK_CLOSEPA);
		}
	}
	else
	{
		UnevalMark mark;
		uneval_expr_begin(&mark);
		unary_expression();
		type = optop->type;
		operand_pop();
		uneval_expr_end(&mark);
	}

	(void)is_type;
	if (scc_type_has_vla(&type))
	{
		scc_push_type_size_operand(&type);
		return;
	}
	size = type_size(&type, &align);
	if (size < 0)
		error("sizeof计算类型尺寸失败");
	{
		Type size_type = int_type;
		size_type.t = T_LONG | T_QUNSIGNED;
		operand_push(&size_type, SC_GLOBAL, size);
	}
}

/* C11 _Alignof：支持 _Alignof(type-name) 与 GNU _Alignof expression。 */
void alignof_expression()
{
	int align, size;
	Type type;

	get_token();
	if (token == TK_OPENPA)
	{
		get_token();
		if (is_type_specifier(token) || token == KW_TYPEDEF)
		{
			type_specifier(&type);
			if (token != TK_CLOSEPA)
				abstract_declarator(&type);
			skip(TK_CLOSEPA);
		}
		else
		{
			UnevalMark mark;
			uneval_expr_begin(&mark);
			expression();
			type = optop->type;
			operand_pop();
			uneval_expr_end(&mark);
			skip(TK_CLOSEPA);
		}
	}
	else
	{
		UnevalMark mark;
		uneval_expr_begin(&mark);
		unary_expression();
		type = optop->type;
		operand_pop();
		uneval_expr_end(&mark);
	}
	size = type_size(&type, &align);
	if (size < 0)
		error("_Alignof计算类型对齐失败");
	{
		Type size_type = int_type;
		size_type.t = T_LONG | T_QUNSIGNED;
		operand_push(&size_type, SC_GLOBAL, align);
	}
}

/***********************************************************
 * 功能:	解析后缀表达式
 *
 * <postfix_expression>::=  <primary_expression> 
 *		{<TK_OPENBR><expression> <TK_CLOSEBR> 
 *		|<TK_OPENPA><TK_CLOSEPA>
 *		|<TK_OPENPA><argument_expression_list><TK_CLOSEPA>
 *		|<TK_DOT><IDENTIFIER> 
 *		|<TK_POINTSTO><IDENTIFIER>}
 **********************************************************/
void postfix_expression()
{
	Symbol *s;
	primary_expression();
    while (1) 
	{
		if (token == TK_DOT || token == TK_POINTSTO) 
		{		
			if (token == TK_POINTSTO) 
                indirection();
            if (optop->r & SC_LVAL)
                cancel_lvalue();
            get_token();
            if ((optop->type.t & T_BTYPE) != T_STRUCT &&
                (optop->type.t & T_BTYPE) != T_UNION)
                expect("结构体变量");
            s = optop->type.ref;
            token |= SC_MEMBER;
            while ((s = s->next) != NULL) 
			{
                if (s->v == token)
                    break;
            }
            if (!s)
                error("没有此成员变量: %s",  get_tkstr(token & ~SC_MEMBER));
            /* 成员变量地址 = 结构变量指针 + 成员变量偏移 */
            optop->type = char_pointer_type; /* 成员变量的偏移是指相对于结构体首地址的字节偏移，因此此处变换类型为字节变量指针 */
            operand_push(&int_type, SC_GLOBAL, s->c);
            gen_op(TK_PLUS);  //执行后optop->value记忆了成员地址
            /* 变换类型为成员变量数据类型 */
            optop->type = s->type;
            optop->bit_width = s->bit_width;
            optop->bit_offset = s->bit_offset;
            /* 数组变量不能充当左值 */
            if (!(optop->type.t & T_ARRAY)) 
			{
                optop->r |= SC_LVAL;
            }
            get_token();
		} 
		else if (token == TK_OPENBR) 
		{
            get_token();
            expression();
            gen_op(TK_PLUS);
            indirection();
            skip(TK_CLOSEBR);
        } 
		else if (token == TK_OPENPA) 
		{
			argument_expression_list();
		}
		else if (token == TK_INC || token == TK_DEC)
		{
			int is_dec = (token == TK_DEC);
			check_lvalue();
			get_token();
			gen_incdec_lvalue(is_dec ? -1 : 1, 1);
		}
		else
			break;
	}

}

/***********************************************************
 * 功能:	解析初等表达式
 *
 * <primary_expression>::=<IDENTIFIER>
 *		|<TK_CINT>
 *		|<TK_CSTR>
 *		|<TK_CCHAR>
 *		|<TK_OPENPA><expression><TK_CLOSEPA>
 **********************************************************/
static int generic_type_equal(Type *a, Type *b);

static int generic_func_equal(Type *fa, Type *fb)
{
	Symbol *pa, *pb;
	Type ra, rb;
	if (!fa->ref || !fb->ref)
		return fa->ref == fb->ref;
	ra = fa->ref->type;
	rb = fb->ref->type;
	if (!generic_type_equal(&ra, &rb))
		return 0;
	pa = fa->ref->next;
	pb = fb->ref->next;
	while (pa && pb)
	{
		if (!generic_type_equal(&pa->type, &pb->type))
			return 0;
		pa = pa->next;
		pb = pb->next;
	}
	return pa == NULL && pb == NULL;
}

static int generic_type_equal(Type *a, Type *b)
{
	int ta = a->t & T_BTYPE;
	int tb = b->t & T_BTYPE;
	if (ta != tb)
		return 0;
	if ((a->t & T_ARRAY) != (b->t & T_ARRAY))
		return 0;
	if ((a->t & T_QMASK) != (b->t & T_QMASK))
		return 0;
	if ((a->t & T_QBOOL) != (b->t & T_QBOOL))
		return 0;
	if (a->t & T_ARRAY)
	{
		if (!a->ref || !b->ref)
			return a->ref == b->ref;
		if (a->ref->c != b->ref->c)
			return 0;
		return generic_type_equal(&a->ref->type, &b->ref->type);
	}
	if (ta == T_PTR)
	{
		if (!a->ref || !b->ref)
			return a->ref == b->ref;
		return generic_type_equal(&a->ref->type, &b->ref->type);
	}
	if (ta == T_FUNC)
		return generic_func_equal(a, b);
	if (ta == T_STRUCT || ta == T_UNION)
		return a->ref == b->ref;
	return 1;
}

/* C 类型兼容性判断（GCC __builtin_types_compatible_p）：
 * 顶层限定符忽略，指针所指类型及其限定符保留比较；数组按元素类型与
 * 已知常量长度比较；函数按返回类型、参数列表与可变参数标志比较；
 * 结构体/联合体按同一标签符号判断。 */
static int types_compatible_rec(Type *a, Type *b, int top)
{
	int qual = T_QCONST | T_QVOLATILE | T_QRESTRICT;
	int signmask = T_QUNSIGNED | T_QSIGNED | T_QLONGLONG | T_QBOOL;
	int ta, tb;

	if (top)
	{
		Type ca = *a, cb = *b;
		ca.t &= ~qual;
		cb.t &= ~qual;
		return types_compatible_rec(&ca, &cb, 0);
	}
	if (!top && (a->t & qual) != (b->t & qual))
		return 0;
	ta = a->t & T_BTYPE;
	tb = b->t & T_BTYPE;
	if (ta != tb)
		return 0;
	if ((a->t & T_ARRAY) != (b->t & T_ARRAY))
		return 0;
	if ((a->t & signmask) != (b->t & signmask))
		return 0;
	if (a->t & T_ARRAY)
	{
		if (!a->ref || !b->ref)
			return 0;
		if (a->ref->c >= 0 && b->ref->c >= 0 && a->ref->c != b->ref->c)
			return 0;
		return types_compatible_rec(&a->ref->type, &b->ref->type, 0);
	}
	if (ta == T_PTR)
	{
		if (!a->ref || !b->ref)
			return a->ref == b->ref;
		return types_compatible_rec(&a->ref->type, &b->ref->type, 0);
	}
	if (ta == T_FUNC)
	{
		Symbol *pa, *pb;
		if (!a->ref || !b->ref)
			return a->ref == b->ref;
		if (!!(a->t & T_QVARIADIC) != !!(b->t & T_QVARIADIC))
			return 0;
		if (!types_compatible_rec(&a->ref->type, &b->ref->type, 1))
			return 0;
		pa = a->ref->next;
		pb = b->ref->next;
		while (pa && pb)
		{
			if (!types_compatible_rec(&pa->type, &pb->type, 1))
				return 0;
			pa = pa->next;
			pb = pb->next;
		}
		return pa == NULL && pb == NULL;
	}
	if (ta == T_STRUCT || ta == T_UNION)
		return a->ref == b->ref;
	return 1;
}

static int types_compatible_p(Type *a, Type *b)
{
	return types_compatible_rec(a, b, 1);
}

static void generic_control_type(Type *src, Type *out)
{
	int t = src->t;
	t &= ~(T_QCONST | T_QVOLATILE | T_QRESTRICT);
	if (t & T_ARRAY)
	{
		out->t = T_PTR;
		out->ref = src->ref;
		return;
	}
	if ((t & T_BTYPE) == T_FUNC)
	{
		Type ft = *src;
		Symbol *tmp = sym_push(SC_ANOM, &ft, 0, 0);
		out->t = T_PTR;
		out->ref = tmp;
		return;
	}
	out->t = t;
	out->ref = src->ref;
}

/* 捕获一个_Generic关联表达式对应的词法单元(不含结尾分隔符) */
static void *generic_capture_expression(void)
{
	int paren = 0, brack = 0, brace = 0;
	tok_capture_begin();
	while (token != TK_EOF)
	{
		if (paren == 0 && brack == 0 && brace == 0 &&
		    (token == TK_COMMA || token == TK_CLOSEPA))
			break;
		if (token == TK_OPENPA) paren++;
		else if (token == TK_CLOSEPA && paren > 0) paren--;
		else if (token == TK_OPENBR) brack++;
		else if (token == TK_CLOSEBR && brack > 0) brack--;
		else if (token == TK_BEGIN) brace++;
		else if (token == TK_END && brace > 0) brace--;
		get_token();
	}
	tok_capture_stop();
	return tok_capture_save(tok_capture_count() - 1);
}

static void generic_selection(void)
{
	Type ctype, conv, atype;
	UnevalMark mark;
	void *chosen = NULL;
	void *default_snap = NULL;
	int have_match = 0, is_default, is_selected;

	get_token(); /* consume _Generic */
	skip(TK_OPENPA);
	/* C11 6.5.1.1: the controlling expression is not evaluated. */
	uneval_expr_begin(&mark);
	assignment_expression();
	ctype = optop->type;
	operand_pop();
	uneval_expr_end(&mark);
	generic_control_type(&ctype, &conv);
	skip(TK_COMMA);
	while (token != TK_CLOSEPA && token != TK_EOF)
	{
		is_default = 0;
		is_selected = 0;
		if (token == KW_DEFAULT)
		{
			is_default = 1;
			get_token();
		}
		else
		{
			if (!type_specifier(&atype))
				error("_Generic关联类型错误");
			if (token != TK_COLON && token != TK_COMMA && token != TK_CLOSEPA)
				abstract_declarator(&atype);
			if (!have_match && generic_type_equal(&conv, &atype))
			{
				have_match = 1;
				is_selected = 1;
			}
		}
		skip(TK_COLON);
		{
			void *snap = generic_capture_expression();
			if (is_selected && !chosen)
				chosen = snap;
			else if (is_default && !default_snap)
				default_snap = snap;
			else
				tok_snap_free(snap);
		}
		if (token == TK_COMMA)
		{
			get_token();
			if (token == TK_CLOSEPA)
				break;
		}
		else
			break;
	}
	skip(TK_CLOSEPA);
	if (!chosen && default_snap)
		chosen = default_snap;
	else if (default_snap && chosen != default_snap)
		tok_snap_free(default_snap);
	if (!chosen)
		error("_Generic没有匹配的类型");
	tok_snap_replay_tail(chosen);
	tok_snap_free(chosen);
	assignment_expression();
}

/* __builtin_offsetof(type-name, member-designator) */
static int offsetof_find_member(Type *t, int name, int *off, Type *out, int depth)
{
	Symbol *m;
	if (depth > 16 || !t || !t->ref)
		return 0;
	if ((t->t & T_ARRAY) ||
	    ((t->t & T_BTYPE) != T_STRUCT && (t->t & T_BTYPE) != T_UNION))
		return 0;
	for (m = t->ref->next; m; m = m->next)
	{
		int mname = m->v & ~SC_MEMBER;
		if (mname != 0 && mname == name)
		{
			*off += m->c;
			*out = m->type;
			return 1;
		}
		if (m->anon_group)
		{
			int saved = *off;
			*off += m->c;
			if (offsetof_find_member(&m->type, name, off, out, depth + 1))
				return 1;
			*off = saved;
		}
	}
	return 0;
}

static long long offsetof_designator(Type *type, int *depth_out)
{
	int off = 0;
	Type cur = *type;
	int guard = 0;

	if (token < TK_IDENT)
		error("offsetof 需要成员标识符");
	while (token >= TK_IDENT || token == TK_DOT || token == TK_OPENBR)
	{
		if (++guard > 32)
			error("offsetof 成员指示符过于复杂");
		if (token == TK_OPENBR)
		{
			long long idx = 0;
			int esize, ealign;
			Type elem;
			get_token();
			if (!try_const_expr(&idx))
				error("offsetof 数组下标必须是常量表达式");
			if (token != TK_CLOSEBR)
				error("offsetof 缺少']'");
			get_token();
			if (!(cur.t & T_ARRAY) || !cur.ref)
				error("offsetof 下标作用于非数组类型");
			elem = cur.ref->type;
			esize = type_size(&elem, &ealign);
			off += (int)(idx * esize);
			cur = elem;
		}
		else
		{
			int name;
			if (token == TK_DOT)
				get_token();
			if (token < TK_IDENT)
				error("offsetof 需要成员标识符");
			name = token;
			get_token();
			if (!offsetof_find_member(&cur, name, &off, &cur, 0))
				error("offsetof 未找到成员: %s", get_tkstr(name));
		}
	}
	*depth_out = off;
	return off;
}

static void builtin_offsetof_expression(void)
{
	Type type, cur;
	int off = 0;
	Type sz_type;

	skip(TK_OPENPA);
	if (!type_specifier(&type))
		error("offsetof 需要类型名");
	if (token != TK_COMMA)
		abstract_declarator(&type);
	skip(TK_COMMA);
	offsetof_designator(&type, &off);
	skip(TK_CLOSEPA);
	sz_type = int_type;
	sz_type.t = T_LONG | T_QUNSIGNED;
	operand_push(&sz_type, SC_GLOBAL, off);
}

static void builtin_types_compatible_expression(void)
{
	Type a, b;
	int res;

	skip(TK_OPENPA);
	if (!type_specifier(&a))
		error("__builtin_types_compatible_p 需要类型名");
	if (token != TK_COMMA)
		abstract_declarator(&a);
	skip(TK_COMMA);
	if (!type_specifier(&b))
		error("__builtin_types_compatible_p 需要类型名");
	if (token != TK_CLOSEPA)
		abstract_declarator(&b);
	skip(TK_CLOSEPA);
	res = types_compatible_p(&a, &b);
	operand_push(&int_type, SC_GLOBAL, res);
}

/* C99 predefined identifier __func__ and GNU __FUNCTION__/__PRETTY_FUNCTION__:
 * emit the current function name as a static char array, like a string literal. */
static void predefined_func_name_expression(void)
{
	Type elem = int_type;
	Type type;
	int addr;
	int n;
	Section *sec;
	const char *name = current_function_name;
	if (!in_function_body)
	{
		error("'__func__'只能在函数内使用");
		name = "";
	}
	elem.t = T_CHAR;
	elem.ref = NULL;
	type = elem;
	mk_pointer(&type);
	type.t |= T_ARRAY;
	n = (int)strlen(name) + 1;
	type.ref->c = n;
	sec = allocate_storage(&type, SC_GLOBAL, 2, 0, &addr);
	var_sym_put(&type, SC_GLOBAL, 0, addr);
	if (sec && sec->data && addr >= 0 && addr + n <= sec->data_offset)
		memcpy(sec->data + addr, name, n);
}

void primary_expression()
{
	int t, r,addr;
    Type type;
    Symbol *s;
	Section *sec=NULL;
	switch(token) 
	{
    case TK_CINT: 
        {
            Type num_type = int_type;
            int lit_u = tkint_unsigned ? T_QUNSIGNED : 0;
            unsigned long long uv = (unsigned long long)tkvalue64;
            if (tkint_long >= 2) {
                if (tkint_unsigned || (tkint_hex && uv > 0x7fffffffffffffffULL))
                    num_type.t = T_LONG | T_QLONGLONG | T_QUNSIGNED;
                else
                    num_type.t = T_LONG | T_QLONGLONG;
            } else if (tkint_long == 1) {
                if (tkint_unsigned)
                    num_type.t = T_LONG | T_QUNSIGNED;
                else if (!tkint_hex || uv <= 0x7fffffffffffffffULL)
                    num_type.t = T_LONG;
                else
                    num_type.t = T_LONG | T_QUNSIGNED;
            } else if (tkint_unsigned) {
                if (uv <= 0xffffffffULL)
                    num_type.t = T_INT | T_QUNSIGNED;
                else if (uv <= 0x7fffffffffffffffULL)
                    num_type.t = T_LONG | T_QUNSIGNED;
                else
                    num_type.t = T_LONG | T_QLONGLONG | T_QUNSIGNED;
            } else if (tkint_hex) {
                if (uv <= 0x7fffffffULL)
                    num_type.t = T_INT;
                else if (uv <= 0xffffffffULL)
                    num_type.t = T_INT | T_QUNSIGNED;
                else if (uv <= 0x7fffffffffffffffULL)
                    num_type.t = T_LONG;
                else
                    num_type.t = T_LONG | T_QLONGLONG | T_QUNSIGNED;
            } else {
                if (uv <= 0x7fffffffULL)
                    num_type.t = T_INT;
                else
                    num_type.t = T_LONG;
            }
            operand_push(&num_type, SC_GLOBAL, tkvalue64);
        }
		get_token();
        break;
    case TK_CFLOAT:
        {
            Type num_type = int_type;
            num_type.t = (tkfloat_kind == 1) ? T_FLOAT : (tkfloat_kind == 2 ? T_LDOUBLE : T_DOUBLE);
            operand_push(&num_type, SC_GLOBAL, tkvalue64);
        }
        get_token();
        break;
    case TK_CCHAR:
        {
            Type ct = int_type;
            long long cv = tkvalue;
            if (tkstr_enc == 2) { ct.t = T_SHORT | T_QUNSIGNED; cv = (unsigned short)tkvalue; }
            else if (tkstr_enc == 3) { ct.t = T_INT | T_QUNSIGNED; cv = (unsigned int)tkvalue; }
            operand_push(&ct, SC_GLOBAL, cv);
        }
		get_token();
        break;
	case TK_CSTR:
        {
            Type elem = str_elem_type_for_enc(tkstr_enc);
            type = elem;
            mk_pointer(&type);
            type.t |= T_ARRAY;
            if (type.ref)
                type.ref->c = str_total_units();
            sec = allocate_storage(&type,SC_GLOBAL, 2, 0, &addr);
            var_sym_put(&type, SC_GLOBAL, 0, addr);
            initializer(&type, addr, sec);
            (void)t;
        }
        break;
	case KW_GENERIC:
		generic_selection();
		break;
	case TK_OPENPA:
		get_token();
		if (token == TK_BEGIN)
		{
			statement_expression();
			skip(TK_CLOSEPA);
		}
		else if (is_type_specifier(token))
		{
			Type ct;
			type_specifier(&ct);
			if (token != TK_CLOSEPA)
				abstract_declarator(&ct);
			skip(TK_CLOSEPA);
			if (token == TK_BEGIN)
			{
				/* C99 compound literal: (type){ initializer-list } */
				int caddr, calign, csize;
				Section *csec;
				if ((ct.t & T_ARRAY) && ct.ref && ct.ref->c < 0)
				{
					int inferred;
					make_unique_array_ref(&ct);
					inferred = infer_array_len(&ct);
					if (inferred >= 0)
						ct.ref->c = inferred;
				}
				{
					int clval = (ct.t & T_ARRAY) ? 0 : SC_LVAL;
				if (global_init_depth > 0)
				{
					csec = allocate_storage(&ct, SC_GLOBAL, 1, 0, &caddr);
					csize = type_size(&ct, &calign);
					initializer(&ct, caddr, csec);
					/* allocate_storage left a global symbol operand at optop */
					optop->type = ct;
					optop->r = (optop->r & ~(SC_VALMASK | SC_LVAL)) | SC_GLOBAL | SC_SYM | clval;
				}
				else
				{
					allocate_storage(&ct, SC_LOCAL, 0, 0, &caddr);
					(void)type_size(&ct, &calign);
					initializer(&ct, caddr, NULL);
					/* Arrays decay to their address (rvalue pointer); aggregates stay lvalues. */
					operand_push(&ct, SC_LOCAL | clval, caddr);
				}
				}
				(void)csize;
			}
			else
			{
				Type cast_t = ct;
				int cast_zero = 0, cast_null_void = 0;
				unary_expression();
				if ((optop->type.t & T_BTYPE) != T_PTR &&
				    (optop->type.t & T_BTYPE) != T_FUNC &&
				    !(optop->type.t & T_ARRAY) &&
				    (optop->r & (SC_VALMASK | SC_LVAL | SC_SYM)) == SC_GLOBAL &&
				    optop->value == 0)
					cast_zero = 1;
				if (optop->r & SC_LVAL)
					load_1(REG_ANY, optop);
				optop->r &= ~SC_LVAL;
				/* C 6.5.4p5: casts strip top-level qualifiers from the result type. */
				cast_t.t &= ~(T_QCONST | T_QVOLATILE | T_QRESTRICT);
				if (cast_zero && (cast_t.t & T_BTYPE) == T_PTR &&
				    cast_t.ref && (cast_t.ref->type.t & T_BTYPE) == T_VOID &&
				    !(cast_t.ref->type.t & (T_QCONST | T_QVOLATILE | T_QRESTRICT)))
					cast_null_void = 1;
				gen_cast(&cast_t);
				if (cast_null_void)
					optop->bit_width = -1;
			}
		}
		else
		{
			expression();
			skip(TK_CLOSEPA);
		}
		break;
	default:
		 t = token;		
		 get_token();
		 if(t < TK_IDENT)
			expect("标识符或常量");
		 if (t >= TK_IDENT) {
			 const char *bname = ((TkWord *)tktable.data[t])->spelling;
			 if (bname && (!strcmp(bname, "__func__") ||
			               !strcmp(bname, "__FUNCTION__") ||
			               !strcmp(bname, "__PRETTY_FUNCTION__"))) {
				 predefined_func_name_expression();
				 break;
			 }
			 if (bname && !strcmp(bname, "__builtin_offsetof")) {
				 builtin_offsetof_expression();
				 break;
			 }
			 if (bname && !strcmp(bname, "__builtin_types_compatible_p")) {
				 builtin_types_compatible_expression();
				 break;
			 }
			 if (bname && !strcmp(bname, "__builtin_va_start")) {
				 skip(TK_OPENPA);
				 skip(TK_CLOSEPA);
				 gen_builtin_va_start();
				 break;
			 }
			 if (bname && !strcmp(bname, "__builtin_va_arg")) {
				 Type vaty;
				 skip(TK_OPENPA);
				 assignment_expression();
				 skip(TK_COMMA);
				 type_specifier(&vaty);
				 if (token != TK_CLOSEPA)
					 abstract_declarator(&vaty);
				 skip(TK_CLOSEPA);
				 gen_builtin_va_arg(&vaty);
				 break;
			 }
		 }
		 s = sym_search(t);
		 if (!s) 
		 { 
			 if (token != TK_OPENPA)
				 error("'%s'未声明\n", get_tkstr(t));
			
			 s = func_sym_push(t, &default_func_type);//允许函数不声明，直接引用
			 s->r = SC_GLOBAL | SC_SYM;
		 }
		r = s->r;
		operand_push(&s->type, r, s->c);
		optop->bit_width = s->bit_width;
		optop->bit_offset = s->bit_offset;
        /* 符号引用，操作数必须记录符号地址 */		
        if (optop->r & SC_SYM) 
		{   
			optop->sym = s;      
            optop->value = 0;  //用于函数调用，及全局变量引用 printf("g_cc=%c\n",g_cc);
        }
		break;
	}
}

/***********************************************************
 * 功能:	解析实参表达式表
 *
 * <argument_expression_list >::=<assignment_expression>
 *		{<TK_COMMA> <assignment_expression>}
 **********************************************************/
void argument_expression_list()
{
	Operand ret;
	Symbol *s,*sa;
	int nb_args;
	if ((optop->type.t & T_BTYPE) == T_FUNC)
		s = optop->type.ref;
	else if ((optop->type.t & T_BTYPE) == T_PTR &&
	         (pointed_type(&optop->type)->t & T_BTYPE) == T_FUNC)
		s = pointed_type(&optop->type)->ref;
	else
	{
		error("调用目标不是函数");
		s = NULL;
	}
	get_token();
	sa = s->next; 
	nb_args = 0;
	ret.type = s->type;
	ret.r = REG_IRET;
	ret.value = 0;
	if (token != TK_CLOSEPA) 
	{
		for(;;) 
		{
			assignment_expression();
			nb_args++;
			if (sa)
				sa = sa->next;
			if (token == TK_CLOSEPA)
				break;
			skip(TK_COMMA);
		}
	}   
	if (sa)
		error("实参个数少于函数形参个数"); //讲一下形参，实参
	skip(TK_CLOSEPA);
#if defined(SCC_TARGET_MACHO) || defined(SCC_TARGET_ELF)
	{
		int rbt = ret.type.t & T_BTYPE;
		if (rbt == T_STRUCT || rbt == T_UNION) {
			int sret_addr;
			allocate_storage(&ret.type, SC_LOCAL, 0, 0, &sret_addr);
			scc_call_sret_addr = sret_addr;
			gen_invoke(nb_args);
			operand_push(&ret.type, SC_LOCAL | SC_LVAL, sret_addr);
		} else {
			gen_invoke(nb_args);
			operand_push(&ret.type, SC_TEMP, 0);
			macho_capture_return(optop);
		}
	}
#else
	gen_invoke(nb_args);
	operand_push(&ret.type, ret.r, ret.value);
#endif
}

/***********************************************************
 * 功能:	缩进n个tab键
 * n:		缩进个数
 **********************************************************/
void print_tab(int n)
{
	int i = 0;
	for(; i < n; i++)
	    printf("\t");
}

/***********************************************************
 * 功能:	语法缩进
 * 通常情况在get_token最后调用，
 * 如果必须根据新取单词类型判断输出格式，则在取该单词前设置syntax_state = SNTX_DELAY，暂不输出，
 * 待取出新单词后，根据单词类型设置syntax_state，重新调用该函数根据syntax_state，进行适当输出
 **********************************************************/
void syntax_indent()
{
	switch(syntax_state)
	{
		case SNTX_NUL:
			color_token(LEX_NORMAL);
			break;	
		case SNTX_SP:
			printf(" ");
			color_token(LEX_NORMAL);
			break;	
		case SNTX_LF_HT:
			{	
				if(token == TK_END)		// 遇到'}',缩进减少一级
				syntax_level--;
				printf("\n");
				print_tab(syntax_level);				
			}
			color_token(LEX_NORMAL);
			break;		
		case SNTX_DELAY:
			break;
	}	
	syntax_state = SNTX_NUL;
}