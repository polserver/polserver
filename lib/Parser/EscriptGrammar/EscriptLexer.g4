lexer grammar EscriptLexer;
channels { COMMENTS }

@lexer::members
{
    int interpolatedStringLevel = 0;
    std::stack<int> curlyLevels;
    // Per interpolated string part: '?' seen at its top brace level whose ':' is still to come.
    std::stack<int> pendingConditionals;
    bool lastToken = false;
    size_t lastTokenType = 0;

    virtual std::unique_ptr<antlr4::Token> nextToken() override
    {
        auto next = Lexer::nextToken();

        if ( next->getChannel() == antlr4::Token::DEFAULT_CHANNEL )
        {
            // Keep track of the last token on the default channel.
            lastToken = true;
            lastTokenType = next->getType();
        }

        if ( next->getType() == QUESTION && interpolatedStringLevel > 0 && !curlyLevels.empty() &&
             curlyLevels.top() == 1 )
        {
            ++pendingConditionals.top();
        }

        return next;
    }

    virtual void reset() override
    {
        lastToken = false;
        lastTokenType = 0;
        interpolatedStringLevel = 0;
        curlyLevels = std::stack<int>();
        pendingConditionals = std::stack<int>();
        Lexer::reset();
    }

    bool isRegexPossible()
    {
        if ( !lastToken )
        {
            // No token has been produced yet: at the start of the input,
            // no division is possible, so a regex literal _is_ possible.
            return true;
        }

        switch ( lastTokenType )
        {
            case EscriptLexer::IDENTIFIER:
            case EscriptLexer::UNINIT:
            case EscriptLexer::BOOL_TRUE:
            case EscriptLexer::BOOL_FALSE:
            case EscriptLexer::RBRACK:
            case EscriptLexer::RPAREN:
            case EscriptLexer::OCT_LITERAL:
            case EscriptLexer::DECIMAL_LITERAL:
            case EscriptLexer::FLOAT_LITERAL:
            case EscriptLexer::HEX_LITERAL:
            case EscriptLexer::BINARY_LITERAL:
            case EscriptLexer::HEX_FLOAT_LITERAL:
            case EscriptLexer::STRING_LITERAL:
            case EscriptLexer::DOUBLE_QUOTE_INSIDE:
            case EscriptLexer::FUNCTION:
            case EscriptLexer::INC:
            case EscriptLexer::DEC:
                // After any of the tokens above, no regex literal can follow.
                return false;
            default:
                // In all other cases, a regex literal _is_ possible.
                return true;
        }
    }
}

// Keywords

IF:                 'if';
THEN:               'then';
ELSEIF:             'elseif';
ENDIF:              'endif';
ELSE:               'else';
                    // '_OptionBracketed';
GOTO:               'goto';
// GOSUB:              'gosub'; // not used??
RETURN:             'return';
TOK_CONST:          'const';
VAR:                'var';
DO:                 'do';
DOWHILE:            'dowhile';
WHILE:              'while';
ENDWHILE:           'endwhile';
EXIT:               'exit';
FUNCTION:           'function';
ENDFUNCTION:        'endfunction';
EXPORTED:           'exported';
USE:                'use';
INCLUDE:            'include';
BREAK:              'break';
CONTINUE:           'continue';
FOR:                'for';
ENDFOR:             'endfor';
TO:                 'to';
// NEXT:               'next'; // not used?
FOREACH:            'foreach';
ENDFOREACH:         'endforeach';
REPEAT:             'repeat';
UNTIL:              'until';
PROGRAM:            'program';
ENDPROGRAM:         'endprogram';
CASE:               'case';
DEFAULT:            'default';
ENDCASE:            'endcase';
ENUM:               'enum';
ENDENUM:            'endenum';
CLASS:              'class';
ENDCLASS:           'endclass';

// Reserved words (future)
DOWNTO:             'downto';
STEP:               'step';
REFERENCE:          'reference';
TOK_OUT:            'out';
INOUT:              'inout';
BYVAL:              'ByVal';
STRING:             'string';
TOK_LONG:           'long';
INTEGER:            'integer';
UNSIGNED:           'unsigned';
SIGNED:             'signed';
REAL:               'real';
FLOAT:              'float';
DOUBLE:             'double';
AS:                 'as';
ELLIPSIS:           '...';

// Operators
AND_A:              '&&';
AND_B:              'and';
fragment AND:       '&&' | 'and';
OR_A:               '||';
OR_B:               'or';
fragment OR:        '||' | 'or';
BANG_A:              '!';
BANG_B:             'not';
fragment BANG:      '!' | 'not';
BYREF:              'byref';
UNUSED:             'unused';
TOK_ERROR:          'error';
HASH:               'hash';
DICTIONARY:         'dictionary';
STRUCT:             'struct';
ARRAY:              'array';
STACK:              'stack';
TOK_IN:             'in';
UNINIT:             'uninit';
BOOL_TRUE:          'true';
BOOL_FALSE:         'false';
IS:                 'is';

// Literals

DECIMAL_LITERAL:    ('0' | [1-9] Digits?);
HEX_LITERAL:        '0' [xX] HexDigits;
OCT_LITERAL:        '0' [0-7]+;
BINARY_LITERAL:     '0' [bB] [01]+;

FLOAT_LITERAL:      (Digits '.' Digits? | '.' Digits) ExponentPart?
             |       Digits ExponentPart
             ;

HEX_FLOAT_LITERAL:  '0' [xX] (HexDigits '.'? | HexDigits? '.' HexDigits) [pP] [+-]? Digits;

STRING_LITERAL:     '"' (~[\\"] | EscapeSequence)* '"';

REGEXP_LITERAL:     '/' RegularExpressionFirstChar RegularExpressionChar* {isRegexPossible()}? '/' Letter*;

INTERPOLATED_STRING_START:   '$"'
    { interpolatedStringLevel++; } -> pushMode(INTERPOLATION_STRING);

// Separators

LPAREN:             '(';
RPAREN:             ')';
LBRACK:             '[';
RBRACK:             ']';
LBRACE:             '{'
{
    if ( interpolatedStringLevel > 0 )
      {
        auto currentLevel = curlyLevels.top();
        curlyLevels.pop();
        curlyLevels.push( currentLevel + 1 );
      }
};
RBRACE:             '}'
{
    if ( interpolatedStringLevel > 0 )
      {
        auto currentLevel = curlyLevels.top();
        curlyLevels.pop();
        curlyLevels.push( currentLevel - 1 );
        if ( curlyLevels.top() == 0 )
        {
          curlyLevels.pop();
          pendingConditionals.pop();
          skip();
          popMode();
        }
      }
};
DOT:                '.';
ARROW:              '->';
MUL:                '*';
DIV:                '/';
MOD:                '%';
ADD:                '+';
SUB:                '-';
ADD_ASSIGN:         '+=';
SUB_ASSIGN:         '-=';
MUL_ASSIGN:         '*=';
DIV_ASSIGN:         '/=';
MOD_ASSIGN:         '%=';
LE:                 '<=';
LT:                 '<';
GE:                 '>=';
GT:                 '>';
RSHIFT:             '>>';
LSHIFT:             '<<';
BITAND:             '&';
CARET:              '^';
BITOR:              '|';
NOTEQUAL_A:         '<>';
NOTEQUAL_B:         '!=';
fragment NOTEQUAL:  '<>' | '!=';
EQUAL_DEPRECATED:   '=';
EQUAL:              '==';
// && covered above
// || covered above
ASSIGN:            ':=';
ADDMEMBER:          '.+';
DELMEMBER:          '.-';
CHKMEMBER:          '.?';

SEMI:               ';';
COMMA:              ',';
TILDE:              '~';
AT:                 '@';

COLONCOLON:         '::';
COLON:              ':'
{
        // At the top brace level of an interpolated string part, a ':' that does not close a
        // '?' starts the format spec. Deeper ':' belong to the code inside the braces.
        if ( interpolatedStringLevel > 0 && curlyLevels.top() == 1 )
        {
            if ( pendingConditionals.top() > 0 )
                --pendingConditionals.top();
            else
                setMode( INTERPOLATION_FORMAT );
        }
};
INC:                '++';
DEC:                '--';

ELVIS:              '?:';
QUESTION:           '?';
// Whitespace and comments

WS:                 [ \t\r\n\u000C]+ -> channel(HIDDEN);
COMMENT:            '/*' .*? '*/'    -> channel(COMMENTS);
LINE_COMMENT:       '//' ~[\r\n]*    -> channel(COMMENTS);

// Identifiers

IDENTIFIER:         Letter LetterOrDigit*;

// Fragment rules

fragment ExponentPart
    : [eE] [+-]? Digits
    ;

// We currently allow all escapes, as they are checked during semantic analysis.
fragment EscapeSequence
    : '\\' [xX] HexDigit HexDigit
    | '\\' .
    ;

fragment HexDigits
    : HexDigit HexDigit*
    ;

fragment HexDigit
    : [0-9a-fA-F]
    ;

fragment Digits
    : [0-9] [0-9]*
    ;

fragment LetterOrDigit
    : Letter
    | [0-9]
    ;

fragment Letter
    : [a-zA-Z$_]
    | ~[\u0000-\u007F\uD800-\uDBFF] // covers all characters above 0x7F which are not a surrogate
    | [\uD800-\uDBFF] [\uDC00-\uDFFF] // covers UTF-16 surrogate pairs encodings for U+10000 to U+10FFFF
    ;

// Yoinked from https://github.com/antlr/grammars-v4/blob/6b517735620223475eefaa85c92f8d6bce15f360/javascript/javascript/JavaScriptLexer.g4

fragment RegularExpressionFirstChar:
    ~[*\r\n\u2028\u2029\\/[]
    | RegularExpressionBackslashSequence
    | '[' RegularExpressionClassChar* ']'
;

fragment RegularExpressionChar:
    ~[\r\n\u2028\u2029\\/[]
    | RegularExpressionBackslashSequence
    | '[' RegularExpressionClassChar* ']'
;

fragment RegularExpressionClassChar: ~[\r\n\u2028\u2029\]\\] | RegularExpressionBackslashSequence;

fragment RegularExpressionBackslashSequence: '\\' ~[\r\n\u2028\u2029];

mode INTERPOLATION_STRING;
DOUBLE_LBRACE_INSIDE:           '{{';
LBRACE_INSIDE:                  '{' { curlyLevels.push(1); pendingConditionals.push(0); } -> pushMode(DEFAULT_MODE);
REGULAR_CHAR_INSIDE:            EscapeSequence;
DOUBLE_QUOTE_INSIDE:            '"' { interpolatedStringLevel--; } -> popMode;
DOUBLE_RBRACE:                  '}}';
STRING_LITERAL_INSIDE:          ~('{' | '}' | '\\' | '"')+;

mode INTERPOLATION_FORMAT;
DOUBLE_RBRACE_INSIDE:           '}}' -> type(FORMAT_STRING);
CLOSE_RBRACE_INSIDE:            '}' { curlyLevels.pop(); pendingConditionals.pop(); }   -> skip, popMode;
FORMAT_STRING:                  ~'}'+;
