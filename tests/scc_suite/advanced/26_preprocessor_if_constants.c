/* M6 preprocessor regression: #if integer/character constants, escape
 * sequences, binary literals, short-circuiting and the ISO C null directive. */
#if '\n' != 10
#error "newline escape in #if"
#endif
#if '\t' != 9
#error "tab escape in #if"
#endif
#if '\0' != 0
#error "NUL octal escape in #if"
#endif
#if '\101' != 65
#error "octal escape in #if"
#endif
#if '\x41' != 65
#error "hex escape in #if"
#endif
#if '\'' != 39
#error "quote escape in #if"
#endif
#if '\\' != 92
#error "backslash escape in #if"
#endif
#if 'A' != 65 || L'A' != 65
#error "plain and wide character constants in #if"
#endif
#if 0b101010 != 42
#error "binary integer literal in #if"
#endif
#if 052 != 42 || 0x2A != 42 || 42U != 42
#error "octal/hex/suffix integer literals in #if"
#endif
#if UNDEFINED_PREPROCESSOR_IDENTIFIER != 0
#error "undefined identifier must evaluate to zero"
#endif
#if 0 && (1 / 0)
#error "short-circuit && in #if"
#endif
#if !(1 || (1 / 0))
#error "short-circuit || in #if"
#endif
#if (1 ? 20 : 30) != 20 || (0 ? 20 : 30) != 30
#error "conditional operator in #if"
#endif
#
# /* comments after a null directive are also ignored */
int main(void)
{
    if ('\n' != 10)
        return 1;
    if ('\0' != 0)
        return 2;
    if (0b101010 != 42)
        return 3;
    return 0;
}
