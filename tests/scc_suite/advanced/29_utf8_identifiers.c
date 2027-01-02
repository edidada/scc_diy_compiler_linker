/*
 * C99/C11 extended identifier regression:
 * - UTF-8 identifiers in declarations, expressions and typedef-like macro use
 * - object-like and function-like macros with UTF-8 names
 * - UTF-8 identifiers preserved by the preprocessor tokenizer and lexer
 */
int printf(const char *fmt, ...);

int привет = 20;
long Lefevre_total = 7;

#define сумма(a, b) ((a) + (b))
#define 答案 сумма(привет, 22)

int main(void)
{
    int Lévy = 答案;
    int 变量 = сумма(Lévy, (int)Lefevre_total);
    printf("%d %ld\n", 变量 - 7, Lefevre_total + 1);
    return (变量 == 49) ? 0 : 1;
}
