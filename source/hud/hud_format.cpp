#include "hud_format.h"

#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

static const std::size_t HUD_LEX_MAX_TOKEN = 256;
static const int HUD_MAX_SKIP_BRACE_DEPTH  = 32;

struct hud_item_token_entry_t {
    std::int32_t tag;
    const char *token;
};

const hud_item_token_entry_t kItemTokens[] = {
    { HUD_ITEM_ARMOR_RA,      "red_armor" },
    { HUD_ITEM_ARMOR_YA,      "yellow_armor" },
    { HUD_ITEM_ARMOR_GA,      "green_armor" },
    { HUD_ITEM_HEALTH_MEGA,   "mega_health" },
    { HUD_ITEM_HEALTH_ULTRA,  "ultra_health" },
    { HUD_ITEM_POWERUP_QUAD,  "quad" },
    { HUD_ITEM_POWERUP_SHELL, "warshell" },
    { HUD_ITEM_POWERUP_REGEN, "regen" },
};

bool HudStrIEq(const char *a, const char *b)
{
    if (!a || !b) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        if (std::tolower((unsigned char)*a) != std::tolower((unsigned char)*b)) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

bool HudIsSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

void HudCopyTrunc(char *dst, std::size_t dst_cap, const char *src,
                  int line, int col, const char *field_name,
                  hud_log_fn log, void *user)
{
    if (!dst || dst_cap == 0) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    const std::size_t src_len = std::strlen(src);
    if (src_len >= dst_cap && log) {
        char msg[256];
        std::snprintf(msg, sizeof(msg),
                      "%d:%d: warning: '%s' exceeds %u chars; truncated",
                      line, col, field_name ? field_name : "token",
                      (unsigned)(dst_cap - 1));
        msg[sizeof(msg) - 1] = '\0';
        log(msg, user);
    }
    std::size_t i = 0;
    while (i + 1 < dst_cap && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

// ---------------------------------------------------------------------------
// Lexer
// ---------------------------------------------------------------------------

enum hud_tok_type_t {
    TOK_EOF = 0,
    TOK_WORD,
    TOK_STRING,
    TOK_LBRACE,
    TOK_RBRACE,
    TOK_SEMI
};

struct hud_token_t {
    hud_tok_type_t type;
    char text[HUD_LEX_MAX_TOKEN];
    int line;
    int col;
    bool truncated;
};

struct hud_lexer_t {
    const char *buf;
    std::size_t len;
    std::size_t pos;
    int line;
    int col;
    hud_log_fn log;
    void *user;
    bool has_peek;
    hud_token_t peek_tok;
    bool fatal_error;
};

void LexWarn(hud_lexer_t *lex, int line, int col, const char *fmt, ...)
{
    if (!lex || !lex->log || !fmt) {
        return;
    }
    char body[384];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(body, sizeof(body), fmt, args);
    va_end(args);
    body[sizeof(body) - 1] = '\0';

    char msg[448];
    std::snprintf(msg, sizeof(msg), "%d:%d: warning: %s", line, col, body);
    msg[sizeof(msg) - 1] = '\0';
    lex->log(msg, lex->user);
}

void LexAdvanceChar(hud_lexer_t *lex)
{
    if (lex->pos >= lex->len) {
        return;
    }
    if (lex->buf[lex->pos] == '\n') {
        ++lex->line;
        lex->col = 1;
    } else {
        ++lex->col;
    }
    ++lex->pos;
}

void LexInit(hud_lexer_t *lex, const char *buf, std::size_t len, hud_log_fn log, void *user)
{
    std::memset(lex, 0, sizeof(*lex));
    lex->buf = buf;
    lex->len = len;
    lex->pos = 0;
    lex->line = 1;
    lex->col = 1;
    lex->log = log;
    lex->user = user;
    lex->has_peek = false;
    lex->fatal_error = false;

    // Skip optional UTF-8 BOM
    if (len >= 3 &&
        (unsigned char)buf[0] == 0xEF &&
        (unsigned char)buf[1] == 0xBB &&
        (unsigned char)buf[2] == 0xBF) {
        lex->pos = 3;
    }
}

void LexSkipTrivia(hud_lexer_t *lex)
{
    while (lex->pos < lex->len) {
        const char c = lex->buf[lex->pos];
        if (c == '\0') {
            break;
        }
        if (HudIsSpace(c)) {
            LexAdvanceChar(lex);
            continue;
        }
        if (c == '/' && lex->pos + 1 < lex->len) {
            const char next = lex->buf[lex->pos + 1];
            if (next == '/') {
                LexAdvanceChar(lex);
                LexAdvanceChar(lex);
                while (lex->pos < lex->len && lex->buf[lex->pos] != '\n' && lex->buf[lex->pos] != '\0') {
                    LexAdvanceChar(lex);
                }
                continue;
            }
            if (next == '*') {
                const int start_line = lex->line;
                const int start_col = lex->col;
                LexAdvanceChar(lex);
                LexAdvanceChar(lex);
                bool closed = false;
                while (lex->pos < lex->len) {
                    if (lex->buf[lex->pos] == '\0') {
                        break;
                    }
                    if (lex->buf[lex->pos] == '*' && lex->pos + 1 < lex->len &&
                        lex->buf[lex->pos + 1] == '/') {
                        LexAdvanceChar(lex);
                        LexAdvanceChar(lex);
                        closed = true;
                        break;
                    }
                    LexAdvanceChar(lex);
                }
                if (!closed) {
                    LexWarn(lex, start_line, start_col, "unterminated block comment");
                }
                continue;
            }
        }
        break;
    }
}

hud_token_t LexReadInternal(hud_lexer_t *lex)
{
    hud_token_t tok;
    std::memset(&tok, 0, sizeof(tok));

    LexSkipTrivia(lex);
    tok.line = lex->line;
    tok.col = lex->col;

    if (lex->pos >= lex->len) {
        tok.type = TOK_EOF;
        return tok;
    }

    const char c = lex->buf[lex->pos];
    if (c == '\0') {
        LexWarn(lex, lex->line, lex->col, "unexpected NUL byte in HUD input");
        lex->fatal_error = true;
        tok.type = TOK_EOF;
        return tok;
    }
    if (c == '{') {
        tok.type = TOK_LBRACE;
        tok.text[0] = '{';
        tok.text[1] = '\0';
        LexAdvanceChar(lex);
        return tok;
    }
    if (c == '}') {
        tok.type = TOK_RBRACE;
        tok.text[0] = '}';
        tok.text[1] = '\0';
        LexAdvanceChar(lex);
        return tok;
    }
    if (c == ';') {
        tok.type = TOK_SEMI;
        tok.text[0] = ';';
        tok.text[1] = '\0';
        LexAdvanceChar(lex);
        return tok;
    }

    if (c == '"') {
        tok.type = TOK_STRING;
        LexAdvanceChar(lex);
        std::size_t out = 0;
        bool closed = false;
        while (lex->pos < lex->len) {
            const char sc = lex->buf[lex->pos];
            if (sc == '\0') {
                LexWarn(lex, lex->line, lex->col, "unexpected NUL byte in string literal");
                lex->fatal_error = true;
                tok.text[out] = '\0';
                return tok;
            }
            if (sc == '"') {
                LexAdvanceChar(lex);
                closed = true;
                break;
            }
            if (sc == '\n' || sc == '\r') {
                break;
            }
            char decoded = sc;
            if (sc == '\\' && lex->pos + 1 < lex->len) {
                const char esc = lex->buf[lex->pos + 1];
                if (esc == '\0') {
                    LexWarn(lex, lex->line, lex->col, "unexpected NUL byte in string literal");
                    lex->fatal_error = true;
                    tok.text[out] = '\0';
                    return tok;
                }
                if (esc == '"' || esc == '\\' || esc == 'n' || esc == 't' || esc == 'r') {
                    LexAdvanceChar(lex);
                    if (esc == 'n') decoded = '\n';
                    else if (esc == 't') decoded = '\t';
                    else if (esc == 'r') decoded = '\r';
                    else decoded = esc;
                }
            }
            LexAdvanceChar(lex);
            if (out + 1 < HUD_LEX_MAX_TOKEN) {
                tok.text[out++] = decoded;
            } else {
                tok.truncated = true;
            }
        }
        tok.text[out] = '\0';
        if (!closed) {
            LexWarn(lex, tok.line, tok.col, "unterminated string literal");
        }
        if (tok.truncated) {
            LexWarn(lex, tok.line, tok.col, "string token exceeds %u chars; truncated",
                    (unsigned)(HUD_LEX_MAX_TOKEN - 1));
        }
        return tok;
    }

    tok.type = TOK_WORD;
    std::size_t out = 0;
    while (lex->pos < lex->len) {
        const char wc = lex->buf[lex->pos];
        if (wc == '\0') {
            LexWarn(lex, lex->line, lex->col, "unexpected NUL byte in HUD input");
            lex->fatal_error = true;
            tok.text[out] = '\0';
            return tok;
        }
        if (HudIsSpace(wc) || wc == '{' || wc == '}' || wc == ';' || wc == '"') {
            break;
        }
        if (wc == '/' && lex->pos + 1 < lex->len &&
            (lex->buf[lex->pos + 1] == '/' || lex->buf[lex->pos + 1] == '*')) {
            break;
        }
        LexAdvanceChar(lex);
        if (out + 1 < HUD_LEX_MAX_TOKEN) {
            tok.text[out++] = wc;
        } else {
            tok.truncated = true;
        }
    }
    tok.text[out] = '\0';
    if (tok.truncated) {
        LexWarn(lex, tok.line, tok.col, "token exceeds %u chars; truncated",
                (unsigned)(HUD_LEX_MAX_TOKEN - 1));
    }
    return tok;
}

const hud_token_t &LexPeek(hud_lexer_t *lex)
{
    if (!lex->has_peek) {
        lex->peek_tok = LexReadInternal(lex);
        lex->has_peek = true;
    }
    return lex->peek_tok;
}

hud_token_t LexNext(hud_lexer_t *lex)
{
    if (lex->has_peek) {
        lex->has_peek = false;
        return lex->peek_tok;
    }
    return LexReadInternal(lex);
}

bool LexHasSameLineArg(hud_lexer_t *lex, int stmt_line)
{
    const hud_token_t &p = LexPeek(lex);
    return !lex->fatal_error &&
           p.type != TOK_EOF && p.type != TOK_SEMI && p.type != TOK_RBRACE &&
           p.type != TOK_LBRACE && p.line == stmt_line;
}

bool ExpectSameLineArg(hud_lexer_t *lex, int stmt_line, int stmt_col, const char *ctx)
{
    if (LexHasSameLineArg(lex, stmt_line)) {
        return true;
    }
    if (lex->fatal_error) {
        return false;
    }
    const hud_token_t &peek = LexPeek(lex);
    const int warn_col = (peek.line == stmt_line) ? peek.col : stmt_col;
    LexWarn(lex, stmt_line, warn_col, "expected argument for '%s'", ctx);
    return false;
}

// ---------------------------------------------------------------------------
// Value parsers
// ---------------------------------------------------------------------------

bool ParseFiniteFloatStr(const char *s, float *out_val)
{
    if (!s || s[0] == '\0') {
        return false;
    }
    char *endptr = nullptr;
    const float v = std::strtof(s, &endptr);
    if (endptr == s || *endptr != '\0' || !std::isfinite(v)) {
        return false;
    }
    *out_val = v;
    return true;
}

bool IsStructuralOrEof(const hud_token_t &t)
{
    return t.type == TOK_EOF || t.type == TOK_LBRACE || t.type == TOK_RBRACE || t.type == TOK_SEMI;
}

bool ParseFiniteFloatToken(hud_lexer_t *lex, float *out_val, const char *ctx,
                           int stmt_line, int stmt_col)
{
    if (!ExpectSameLineArg(lex, stmt_line, stmt_col, ctx)) {
        return false;
    }
    const hud_token_t tok = LexNext(lex);
    float v = 0.0f;
    if (!ParseFiniteFloatStr(tok.text, &v)) {
        LexWarn(lex, tok.line, tok.col, "invalid float '%s' for '%s'", tok.text, ctx);
        return false;
    }
    *out_val = v;
    return true;
}

bool ParseIntToken(hud_lexer_t *lex, int *out_val, const char *ctx,
                   int stmt_line, int stmt_col)
{
    if (!ExpectSameLineArg(lex, stmt_line, stmt_col, ctx)) {
        return false;
    }
    const hud_token_t tok = LexNext(lex);
    char *endptr = nullptr;
    const long v = std::strtol(tok.text, &endptr, 10);
    if (endptr == tok.text || *endptr != '\0') {
        LexWarn(lex, tok.line, tok.col, "invalid integer '%s' for '%s'", tok.text, ctx);
        return false;
    }
    if (v < -1000000L || v > 1000000L) {
        LexWarn(lex, tok.line, tok.col, "out-of-range integer '%s' for '%s'", tok.text, ctx);
        return false;
    }
    *out_val = (int)v;
    return true;
}

bool ParseBoolToken(hud_lexer_t *lex, bool *out_val, const char *ctx,
                    int stmt_line, int stmt_col)
{
    if (!ExpectSameLineArg(lex, stmt_line, stmt_col, ctx)) {
        return false;
    }
    const hud_token_t tok = LexNext(lex);
    if (std::strcmp(tok.text, "1") == 0 || HudStrIEq(tok.text, "true") ||
        HudStrIEq(tok.text, "yes") || HudStrIEq(tok.text, "on")) {
        *out_val = true;
        return true;
    }
    if (std::strcmp(tok.text, "0") == 0 || HudStrIEq(tok.text, "false") ||
        HudStrIEq(tok.text, "no") || HudStrIEq(tok.text, "off")) {
        *out_val = false;
        return true;
    }
    LexWarn(lex, tok.line, tok.col, "invalid boolean '%s' for '%s'", tok.text, ctx);
    return false;
}

bool ParseDimToken(hud_lexer_t *lex, hud_dim_t *out_dim, const char *ctx,
                   int stmt_line, int stmt_col)
{
    if (!ExpectSameLineArg(lex, stmt_line, stmt_col, ctx)) {
        return false;
    }
    const hud_token_t tok = LexNext(lex);
    char *endptr = nullptr;
    const float v = std::strtof(tok.text, &endptr);
    if (endptr == tok.text || !std::isfinite(v)) {
        LexWarn(lex, tok.line, tok.col, "invalid dimension '%s' for '%s'", tok.text, ctx);
        return false;
    }

    hud_unit_t unit = HUD_UNIT_HU;
    if (*endptr == '\0' || HudStrIEq(endptr, "hu")) {
        unit = HUD_UNIT_HU;
    } else if (std::strcmp(endptr, "%") == 0) {
        unit = HUD_UNIT_PCT;
    } else if (HudStrIEq(endptr, "px")) {
        unit = HUD_UNIT_PX;
    } else {
        LexWarn(lex, tok.line, tok.col, "unknown unit suffix '%s' for '%s'", endptr, ctx);
        return false;
    }

    out_dim->value = v;
    out_dim->unit = unit;
    return true;
}

bool ParseColor4(hud_lexer_t *lex, float out_color[4], const char *ctx,
                 int stmt_line, int stmt_col)
{
    float tmp[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    for (int i = 0; i < 4; ++i) {
        if (!ParseFiniteFloatToken(lex, &tmp[i], ctx, stmt_line, stmt_col)) {
            return false;
        }
        if (tmp[i] < 0.0f) tmp[i] = 0.0f;
        if (tmp[i] > 1.0f) tmp[i] = 1.0f;
    }
    for (int i = 0; i < 4; ++i) {
        out_color[i] = tmp[i];
    }
    return true;
}

bool ConsumeValueToken(hud_lexer_t *lex, hud_token_t *out_tok, const char *ctx,
                       int stmt_line, int stmt_col)
{
    if (!ExpectSameLineArg(lex, stmt_line, stmt_col, ctx)) {
        return false;
    }
    *out_tok = LexNext(lex);
    return true;
}

bool ParseAspectRatio(hud_lexer_t *lex, float *out_aspect, int stmt_line, int stmt_col)
{
    hud_token_t tok;
    if (!ConsumeValueToken(lex, &tok, "safe_aspect", stmt_line, stmt_col)) {
        return false;
    }
    const char *colon = std::strchr(tok.text, ':');
    if (colon) {
        char lhs_buf[64];
        const std::size_t lhs_len = (std::size_t)(colon - tok.text);
        if (lhs_len == 0 || lhs_len >= sizeof(lhs_buf)) {
            LexWarn(lex, tok.line, tok.col, "invalid aspect ratio '%s'", tok.text);
            return false;
        }
        std::memcpy(lhs_buf, tok.text, lhs_len);
        lhs_buf[lhs_len] = '\0';

        float w = 0.0f;
        float h = 0.0f;
        if (!ParseFiniteFloatStr(lhs_buf, &w) || !ParseFiniteFloatStr(colon + 1, &h) ||
            !(w > 0.0f) || !(h > 0.0f)) {
            LexWarn(lex, tok.line, tok.col, "invalid aspect ratio '%s'", tok.text);
            return false;
        }
        const float ratio = w / h;
        if (!std::isfinite(ratio) || !(ratio > 0.0f)) {
            LexWarn(lex, tok.line, tok.col, "invalid aspect ratio '%s'", tok.text);
            return false;
        }
        *out_aspect = (ratio > 16.0f) ? 16.0f : ((ratio < 0.1f) ? 0.1f : ratio);
        return true;
    }

    float v = 0.0f;
    if (!ParseFiniteFloatStr(tok.text, &v) || v < 0.0f) {
        LexWarn(lex, tok.line, tok.col, "invalid safe_aspect '%s'", tok.text);
        return false;
    }
    if (v > 16.0f) {
        v = 16.0f;
    }
    *out_aspect = v;
    return true;
}

bool ParseAnchorH(const char *s, hud_anchor_h_t *out_h)
{
    if (HudStrIEq(s, "left") || std::strcmp(s, "0") == 0) {
        *out_h = HUD_ANCHOR_LEFT;
        return true;
    }
    if (HudStrIEq(s, "center") || std::strcmp(s, "1") == 0) {
        *out_h = HUD_ANCHOR_CENTER;
        return true;
    }
    if (HudStrIEq(s, "right") || std::strcmp(s, "2") == 0) {
        *out_h = HUD_ANCHOR_RIGHT;
        return true;
    }
    return false;
}

bool ParseAnchorV(const char *s, hud_anchor_v_t *out_v)
{
    if (HudStrIEq(s, "top") || std::strcmp(s, "0") == 0) {
        *out_v = HUD_ANCHOR_TOP;
        return true;
    }
    if (HudStrIEq(s, "middle") || std::strcmp(s, "1") == 0) {
        *out_v = HUD_ANCHOR_MIDDLE;
        return true;
    }
    if (HudStrIEq(s, "bottom") || std::strcmp(s, "2") == 0) {
        *out_v = HUD_ANCHOR_BOTTOM;
        return true;
    }
    return false;
}

bool ParseFontStyle(const char *s, std::uint8_t *out_style)
{
    if (HudStrIEq(s, "normal")) {
        *out_style = HUD_FONT_NORMAL;
        return true;
    }
    if (HudStrIEq(s, "italic")) {
        *out_style = HUD_FONT_ITALIC;
        return true;
    }
    if (HudStrIEq(s, "bold")) {
        *out_style = HUD_FONT_BOLD;
        return true;
    }
    if (HudStrIEq(s, "bold-italic") || HudStrIEq(s, "bold_italic")) {
        *out_style = HUD_FONT_BOLD_ITALIC;
        return true;
    }
    return false;
}

bool ParseRuleOp(const char *s, hud_rule_op_t *out_op)
{
    if (std::strcmp(s, "<") == 0 || HudStrIEq(s, "lt")) { *out_op = RULE_LT; return true; }
    if (std::strcmp(s, "<=") == 0 || HudStrIEq(s, "le")) { *out_op = RULE_LE; return true; }
    if (std::strcmp(s, ">") == 0 || HudStrIEq(s, "gt")) { *out_op = RULE_GT; return true; }
    if (std::strcmp(s, ">=") == 0 || HudStrIEq(s, "ge")) { *out_op = RULE_GE; return true; }
    if (std::strcmp(s, "==") == 0 || HudStrIEq(s, "eq")) { *out_op = RULE_EQ; return true; }
    if (std::strcmp(s, "!=") == 0 || HudStrIEq(s, "ne")) { *out_op = RULE_NE; return true; }
    return false;
}

struct hud_vis_token_entry_t {
    const char *name;
    std::uint32_t bit;
    int category; // 0 = viewer, 1 = gametype, 2 = state
};

const hud_vis_token_entry_t kVisTokens[] = {
    { "playing",    HUD_VIS_PLAYING,    0 },
    { "spectating", HUD_VIS_SPECTATING, 0 },
    { "chasing",    HUD_VIS_CHASING,    0 },
    { "team",       HUD_VIS_TEAM_MODE,  1 },
    { "ffa",        HUD_VIS_FFA_MODE,   1 },
    { "race",       HUD_VIS_RACE_MODE,  1 },
    { "instagib",   HUD_VIS_INSTAGIB,   1 },
    { "tutorial",   HUD_VIS_TUTORIAL,   1 },
    { "warmup",     HUD_VIS_WARMUP,     2 },
    { "postmatch",  HUD_VIS_POSTMATCH,  2 },
    { "scoreboard", HUD_VIS_SCOREBOARD, 2 },
    { "demo",       HUD_VIS_DEMO,       2 },
};

bool LookupVisToken(const char *s, std::uint32_t *out_bit, int *out_cat)
{
    for (std::size_t i = 0; i < sizeof(kVisTokens) / sizeof(kVisTokens[0]); ++i) {
        if (HudStrIEq(kVisTokens[i].name, s)) {
            *out_bit = kVisTokens[i].bit;
            *out_cat = kVisTokens[i].category;
            return true;
        }
    }
    return false;
}

bool SkipBraceBlock(hud_lexer_t *lex, int open_line, int open_col)
{
    int depth = 1;
    while (depth > 0) {
        const hud_token_t tok = LexNext(lex);
        if (tok.type == TOK_EOF) {
            LexWarn(lex, open_line, open_col, "unclosed '{' block");
            lex->fatal_error = true;
            return false;
        }
        if (tok.type == TOK_LBRACE) {
            ++depth;
            if (depth > HUD_MAX_SKIP_BRACE_DEPTH) {
                LexWarn(lex, tok.line, tok.col, "brace nesting exceeds maximum (%d)",
                        HUD_MAX_SKIP_BRACE_DEPTH);
                lex->fatal_error = true;
                return false;
            }
        } else if (tok.type == TOK_RBRACE) {
            --depth;
        }
    }
    return true;
}

bool SkipUnknownStatement(hud_lexer_t *lex, int stmt_line)
{
    bool ended_with_semi_or_rbrace = false;
    while (true) {
        const hud_token_t &p = LexPeek(lex);
        if (p.type == TOK_EOF) {
            return !lex->fatal_error;
        }
        if (p.type == TOK_RBRACE) {
            ended_with_semi_or_rbrace = true;
            break;
        }
        if (p.type == TOK_SEMI) {
            LexNext(lex);
            ended_with_semi_or_rbrace = true;
            break;
        }
        if (p.type == TOK_LBRACE) {
            const hud_token_t lbrace = LexNext(lex);
            return SkipBraceBlock(lex, lbrace.line, lbrace.col);
        }
        if (p.line != stmt_line) {
            break;
        }
        LexNext(lex);
    }

    if (!ended_with_semi_or_rbrace && LexPeek(lex).type == TOK_LBRACE) {
        const hud_token_t lbrace = LexNext(lex);
        return SkipBraceBlock(lex, lbrace.line, lbrace.col);
    }
    return true;
}

bool ParseRuleBlock(hud_lexer_t *lex, hud_widget_t *w, int stmt_line)
{
    hud_token_t stat_tok;
    hud_token_t op_tok;
    hud_token_t thr_tok;
    std::memset(&stat_tok, 0, sizeof(stat_tok));
    std::memset(&op_tok, 0, sizeof(op_tok));
    std::memset(&thr_tok, 0, sizeof(thr_tok));

    hud_rule_stat_t stat_id = HUD_STAT_NONE;
    hud_rule_op_t op = RULE_EQ;
    float threshold = 0.0f;
    bool valid_header = true;

    if (!ConsumeValueToken(lex, &stat_tok, "rule.stat", stmt_line, 1)) {
        valid_header = false;
    } else if (stat_tok.type != TOK_WORD || !HudRuleStatFromName(stat_tok.text, &stat_id) ||
               stat_id == HUD_STAT_NONE) {
        LexWarn(lex, stat_tok.line, stat_tok.col, "unknown rule stat '%s'", stat_tok.text);
        valid_header = false;
    }

    if (!ConsumeValueToken(lex, &op_tok, "rule.op", stmt_line, 1)) {
        valid_header = false;
    } else if (op_tok.type != TOK_WORD || !ParseRuleOp(op_tok.text, &op)) {
        LexWarn(lex, op_tok.line, op_tok.col, "unknown rule operator '%s'", op_tok.text);
        valid_header = false;
    }

    if (!ConsumeValueToken(lex, &thr_tok, "rule.threshold", stmt_line, 1)) {
        valid_header = false;
    } else {
        std::int32_t item_tag = 0;
        if (stat_id == HUD_STAT_PICKUP_ITEM && HudItemTokenToTag(thr_tok.text, &item_tag)) {
            threshold = (float)item_tag;
        } else if (!ParseFiniteFloatStr(thr_tok.text, &threshold)) {
            LexWarn(lex, thr_tok.line, thr_tok.col, "invalid rule threshold '%s'", thr_tok.text);
            valid_header = false;
        }
    }

    const hud_token_t lbrace = LexNext(lex);
    if (lbrace.type != TOK_LBRACE) {
        LexWarn(lex, lbrace.line, lbrace.col, "expected '{' to start rule block");
        lex->fatal_error = true;
        return false;
    }

    if (!valid_header || w->style.num_rules >= HUD_MAX_RULES) {
        if (valid_header && w->style.num_rules >= HUD_MAX_RULES) {
            LexWarn(lex, stat_tok.line, stat_tok.col,
                    "rule cap (%d) exceeded; skipping rule", HUD_MAX_RULES);
        }
        return SkipBraceBlock(lex, lbrace.line, lbrace.col);
    }

    hud_color_rule_t rule;
    std::memset(&rule, 0, sizeof(rule));
    rule.stat_id = stat_id;
    rule.op = op;
    rule.threshold = threshold;

    while (true) {
        const hud_token_t tok = LexNext(lex);
        if (tok.type == TOK_EOF) {
            LexWarn(lex, lbrace.line, lbrace.col, "unclosed rule '{' block");
            lex->fatal_error = true;
            return false;
        }
        if (tok.type == TOK_RBRACE) {
            break;
        }
        if (tok.type == TOK_SEMI) {
            continue;
        }
        if (tok.type != TOK_WORD) {
            LexWarn(lex, tok.line, tok.col, "unexpected token '%s' in rule block", tok.text);
            if (!SkipUnknownStatement(lex, tok.line)) {
                return false;
            }
            continue;
        }

        if (HudStrIEq(tok.text, "fg")) {
            if (ParseColor4(lex, rule.fg_color, "rule.fg", tok.line, tok.col)) {
                rule.override_fg = true;
            }
        } else if (HudStrIEq(tok.text, "bg")) {
            if (ParseColor4(lex, rule.bg_color, "rule.bg", tok.line, tok.col)) {
                rule.override_bg = true;
            }
        } else if (HudStrIEq(tok.text, "pulse")) {
            ParseBoolToken(lex, &rule.pulse, "rule.pulse", tok.line, tok.col);
        } else {
            LexWarn(lex, tok.line, tok.col, "unknown rule key '%s'", tok.text);
            if (!SkipUnknownStatement(lex, tok.line)) {
                return false;
            }
        }
    }

    w->style.rules[w->style.num_rules++] = rule;
    return true;
}

bool ParseWidgetBlock(hud_lexer_t *lex, hud_profile_t *profile)
{
    const hud_token_t id_tok = LexNext(lex);
    if (id_tok.type != TOK_WORD && id_tok.type != TOK_STRING) {
        LexWarn(lex, id_tok.line, id_tok.col, "expected widget id");
        lex->fatal_error = true;
        return false;
    }

    const hud_token_t lbrace = LexNext(lex);
    if (lbrace.type != TOK_LBRACE) {
        LexWarn(lex, lbrace.line, lbrace.col, "expected '{' after widget '%s'", id_tok.text);
        lex->fatal_error = true;
        return false;
    }

    if (profile->num_widgets >= HUD_MAX_WIDGETS) {
        LexWarn(lex, id_tok.line, id_tok.col,
                "widget cap (%d) exceeded; skipping widget '%s'",
                HUD_MAX_WIDGETS, id_tok.text);
        return SkipBraceBlock(lex, lbrace.line, lbrace.col);
    }

    hud_widget_t w;
    HudWidgetInitDefault(&w, HUD_W_HEALTH);
    HudCopyTrunc(w.id, sizeof(w.id), id_tok.text, id_tok.line, id_tok.col, "widget.id",
                 lex->log, lex->user);

    while (true) {
        const hud_token_t tok = LexNext(lex);
        if (tok.type == TOK_EOF) {
            LexWarn(lex, lbrace.line, lbrace.col, "unclosed widget '%s' '{' block", w.id);
            lex->fatal_error = true;
            return false;
        }
        if (tok.type == TOK_RBRACE) {
            break;
        }
        if (tok.type == TOK_SEMI) {
            continue;
        }
        if (tok.type != TOK_WORD) {
            LexWarn(lex, tok.line, tok.col, "unexpected token '%s' in widget '%s'", tok.text, w.id);
            if (!SkipUnknownStatement(lex, tok.line)) {
                return false;
            }
            continue;
        }

        const char *k = tok.text;
        if (HudStrIEq(k, "type")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, "type", tok.line, tok.col)) {
                hud_widget_type_t wt = HUD_W_HEALTH;
                if (HudWidgetTypeFromName(v.text, &wt)) {
                    w.type = wt;
                } else {
                    LexWarn(lex, v.line, v.col, "unknown widget type '%s'", v.text);
                }
            }
        } else if (HudStrIEq(k, "parent")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, "parent", tok.line, tok.col)) {
                HudCopyTrunc(w.parent_id, sizeof(w.parent_id), v.text, v.line, v.col, "parent",
                             lex->log, lex->user);
            }
        } else if (HudStrIEq(k, "enabled")) {
            ParseBoolToken(lex, &w.enabled, "enabled", tok.line, tok.col);
        } else if (HudStrIEq(k, "locked")) {
            ParseBoolToken(lex, &w.locked, "locked", tok.line, tok.col);
        } else if (HudStrIEq(k, "safe_area")) {
            ParseBoolToken(lex, &w.use_safe_area, "safe_area", tok.line, tok.col);
        } else if (HudStrIEq(k, "parent_vis")) {
            ParseBoolToken(lex, &w.inherit_vis, "parent_vis", tok.line, tok.col);
        } else if (HudStrIEq(k, "z_order")) {
            int z = 0;
            if (ParseIntToken(lex, &z, "z_order", tok.line, tok.col)) {
                if (z < -32768) z = -32768;
                if (z > 32767) z = 32767;
                w.z_order = (std::int16_t)z;
            }
        } else if (HudStrIEq(k, "anchor")) {
            hud_token_t htok;
            hud_token_t vtok;
            if (ConsumeValueToken(lex, &htok, "anchor.h", tok.line, tok.col)) {
                hud_anchor_h_t ah = w.anchor_h;
                if (!ParseAnchorH(htok.text, &ah)) {
                    LexWarn(lex, htok.line, htok.col, "invalid horizontal anchor '%s'", htok.text);
                } else {
                    w.anchor_h = ah;
                }
            }
            if (ConsumeValueToken(lex, &vtok, "anchor.v", tok.line, tok.col)) {
                hud_anchor_v_t av = w.anchor_v;
                if (!ParseAnchorV(vtok.text, &av)) {
                    LexWarn(lex, vtok.line, vtok.col, "invalid vertical anchor '%s'", vtok.text);
                } else {
                    w.anchor_v = av;
                }
            }
        } else if (HudStrIEq(k, "pivot")) {
            hud_token_t htok;
            hud_token_t vtok;
            if (ConsumeValueToken(lex, &htok, "pivot.h", tok.line, tok.col)) {
                hud_anchor_h_t ph = w.pivot_h;
                if (!ParseAnchorH(htok.text, &ph)) {
                    LexWarn(lex, htok.line, htok.col, "invalid horizontal pivot '%s'", htok.text);
                } else {
                    w.pivot_h = ph;
                }
            }
            if (ConsumeValueToken(lex, &vtok, "pivot.v", tok.line, tok.col)) {
                hud_anchor_v_t pv = w.pivot_v;
                if (!ParseAnchorV(vtok.text, &pv)) {
                    LexWarn(lex, vtok.line, vtok.col, "invalid vertical pivot '%s'", vtok.text);
                } else {
                    w.pivot_v = pv;
                }
            }
        } else if (HudStrIEq(k, "pos")) {
            ParseDimToken(lex, &w.x, "pos.x", tok.line, tok.col);
            ParseDimToken(lex, &w.y, "pos.y", tok.line, tok.col);
        } else if (HudStrIEq(k, "size")) {
            hud_dim_t dw = w.w;
            hud_dim_t dh = w.h;
            if (ParseDimToken(lex, &dw, "size.w", tok.line, tok.col)) {
                if (dw.value < 0.0f) {
                    LexWarn(lex, tok.line, tok.col, "negative width clamped to 0");
                    dw.value = 0.0f;
                }
                w.w = dw;
            }
            if (ParseDimToken(lex, &dh, "size.h", tok.line, tok.col)) {
                if (dh.value < 0.0f) {
                    LexWarn(lex, tok.line, tok.col, "negative height clamped to 0");
                    dh.value = 0.0f;
                }
                w.h = dh;
            }
        } else if (HudStrIEq(k, "vis")) {
            w.vis_viewer_any = 0u;
            w.vis_gametype_any = 0u;
            w.vis_state_all = 0u;
            w.vis_forbid = 0u;
            while (LexHasSameLineArg(lex, tok.line)) {
                const hud_token_t vt = LexNext(lex);
                const char *name = vt.text;
                bool negate = false;
                if (name[0] == '!') {
                    negate = true;
                    ++name;
                }
                std::uint32_t bit = 0u;
                int cat = 0;
                if (!LookupVisToken(name, &bit, &cat)) {
                    LexWarn(lex, vt.line, vt.col, "unknown vis flag '%s'", vt.text);
                    continue;
                }
                if (negate) {
                    w.vis_forbid |= bit;
                } else if (cat == 0) {
                    w.vis_viewer_any |= bit;
                } else if (cat == 1) {
                    w.vis_gametype_any |= bit;
                } else {
                    w.vis_state_all |= bit;
                }
            }
        } else if (HudStrIEq(k, "font")) {
            hud_token_t fam;
            int fam_line = tok.line;
            int fam_col = tok.col;
            if (ConsumeValueToken(lex, &fam, "font.family", tok.line, tok.col)) {
                fam_line = fam.line;
                fam_col = fam.col;
                HudCopyTrunc(w.style.font_family, sizeof(w.style.font_family), fam.text,
                             fam.line, fam.col, "font_family", lex->log, lex->user);
            }
            float fsize = w.style.font_size;
            if (ParseFiniteFloatToken(lex, &fsize, "font.size", tok.line, tok.col)) {
                if (fsize <= 0.0f) {
                    LexWarn(lex, fam_line, fam_col, "font size <= 0 reset to default");
                } else {
                    w.style.font_size = (fsize > 256.0f) ? 256.0f : fsize;
                }
            }
            if (LexHasSameLineArg(lex, tok.line)) {
                const hud_token_t &p = LexPeek(lex);
                std::uint8_t fs = HUD_FONT_NORMAL;
                if (ParseFontStyle(p.text, &fs)) {
                    LexNext(lex);
                    w.style.font_style = fs;
                }
            }
        } else if (HudStrIEq(k, "text_shadow")) {
            ParseBoolToken(lex, &w.style.text_shadow, "text_shadow", tok.line, tok.col);
        } else if (HudStrIEq(k, "shadow_offset")) {
            ParseDimToken(lex, &w.style.shadow_offset, "shadow_offset", tok.line, tok.col);
        } else if (HudStrIEq(k, "shadow_color")) {
            ParseColor4(lex, w.style.shadow_color, "shadow_color", tok.line, tok.col);
        } else if (HudStrIEq(k, "fg")) {
            ParseColor4(lex, w.style.fg_color, "fg", tok.line, tok.col);
        } else if (HudStrIEq(k, "accent")) {
            ParseColor4(lex, w.style.accent_color, "accent", tok.line, tok.col);
        } else if (HudStrIEq(k, "bg")) {
            ParseColor4(lex, w.style.bg_color, "bg", tok.line, tok.col);
        } else if (HudStrIEq(k, "border_color")) {
            ParseColor4(lex, w.style.border_color, "border_color", tok.line, tok.col);
        } else if (HudStrIEq(k, "border")) {
            hud_dim_t bw = w.style.border_width;
            if (ParseDimToken(lex, &bw, "border", tok.line, tok.col)) {
                if (bw.value < 0.0f) {
                    LexWarn(lex, tok.line, tok.col, "negative border width clamped to 0");
                    bw.value = 0.0f;
                }
                w.style.border_width = bw;
            }
        } else if (HudStrIEq(k, "corner_radius")) {
            hud_dim_t cr = w.style.corner_radius;
            if (ParseDimToken(lex, &cr, "corner_radius", tok.line, tok.col)) {
                if (cr.value < 0.0f) {
                    LexWarn(lex, tok.line, tok.col, "negative corner radius clamped to 0");
                    cr.value = 0.0f;
                }
                w.style.corner_radius = cr;
            }
        } else if (HudStrIEq(k, "padding")) {
            float px = w.style.padding_x;
            float py = w.style.padding_y;
            if (ParseFiniteFloatToken(lex, &px, "padding.x", tok.line, tok.col)) {
                w.style.padding_x = (px < 0.0f) ? 0.0f : px;
            }
            if (ParseFiniteFloatToken(lex, &py, "padding.y", tok.line, tok.col)) {
                w.style.padding_y = (py < 0.0f) ? 0.0f : py;
            }
        } else if (HudStrIEq(k, "team_color")) {
            ParseBoolToken(lex, &w.style.use_team_color, "team_color", tok.line, tok.col);
        } else if (HudStrIEq(k, "bar_mode")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, "bar_mode", tok.line, tok.col)) {
                if (HudStrIEq(v.text, "none") || std::strcmp(v.text, "0") == 0) {
                    w.style.bar_mode = HUD_BAR_NONE;
                } else if (HudStrIEq(v.text, "horizontal") || std::strcmp(v.text, "1") == 0) {
                    w.style.bar_mode = HUD_BAR_HORIZONTAL;
                } else if (HudStrIEq(v.text, "vertical") || std::strcmp(v.text, "2") == 0) {
                    w.style.bar_mode = HUD_BAR_VERTICAL;
                } else if (HudStrIEq(v.text, "segmented") || std::strcmp(v.text, "3") == 0) {
                    w.style.bar_mode = HUD_BAR_SEGMENTED;
                } else {
                    LexWarn(lex, v.line, v.col, "invalid bar_mode '%s'", v.text);
                }
            }
        } else if (HudStrIEq(k, "bar_segments")) {
            int segs = static_cast<int>(w.style.bar_segments);
            if (ParseIntToken(lex, &segs, "bar_segments", tok.line, tok.col)) {
                if (segs < 2 || segs > 50) {
                    LexWarn(lex, tok.line, tok.col, "bar_segments %d clamped to 2..50", segs);
                    if (segs < 2) segs = 2;
                    if (segs > 50) segs = 50;
                }
                w.style.bar_segments = static_cast<std::uint8_t>(segs);
            }
        } else if (HudStrIEq(k, "bar_segment_gap")) {
            float gap_hu = w.style.bar_segment_gap;
            if (ParseFiniteFloatToken(lex, &gap_hu, "bar_segment_gap", tok.line, tok.col)) {
                if (gap_hu < 0.0f) {
                    LexWarn(lex, tok.line, tok.col, "bar_segment_gap < 0 clamped to 0");
                    gap_hu = 0.0f;
                } else if (gap_hu > 16.0f) {
                    LexWarn(lex, tok.line, tok.col, "bar_segment_gap > 16 clamped to 16");
                    gap_hu = 16.0f;
                }
                w.style.bar_segment_gap = gap_hu;
            }
        } else if (HudStrIEq(k, "layout")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, "layout", tok.line, tok.col)) {
                if (HudStrIEq(v.text, "horizontal") || std::strcmp(v.text, "0") == 0) {
                    w.style.layout_dir = 0;
                } else if (HudStrIEq(v.text, "vertical") || std::strcmp(v.text, "1") == 0) {
                    w.style.layout_dir = 1;
                } else {
                    LexWarn(lex, v.line, v.col, "invalid layout '%s'", v.text);
                }
            }
        } else if (HudStrIEq(k, "text_align")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, "text_align", tok.line, tok.col)) {
                if (HudStrIEq(v.text, "left") || std::strcmp(v.text, "0") == 0) {
                    w.style.text_align = 0;
                } else if (HudStrIEq(v.text, "center") || std::strcmp(v.text, "1") == 0) {
                    w.style.text_align = 1;
                } else if (HudStrIEq(v.text, "right") || std::strcmp(v.text, "2") == 0) {
                    w.style.text_align = 2;
                } else {
                    LexWarn(lex, v.line, v.col, "invalid text_align '%s'", v.text);
                }
            }
        } else if (HudStrIEq(k, "text_valign")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, "text_valign", tok.line, tok.col)) {
                if (HudStrIEq(v.text, "middle") || std::strcmp(v.text, "0") == 0) {
                    w.style.text_valign = 0;
                } else if (HudStrIEq(v.text, "top") || std::strcmp(v.text, "1") == 0) {
                    w.style.text_valign = 1;
                } else if (HudStrIEq(v.text, "bottom") || std::strcmp(v.text, "2") == 0) {
                    w.style.text_valign = 2;
                } else {
                    LexWarn(lex, v.line, v.col, "invalid text_valign '%s'", v.text);
                }
            }
        } else if (HudStrIEq(k, "icon_size")) {
            float sz = w.style.icon_size;
            if (ParseFiniteFloatToken(lex, &sz, "icon_size", tok.line, tok.col)) {
                if (sz <= 0.0f) {
                    LexWarn(lex, tok.line, tok.col, "icon_size <= 0 clamped to 1");
                    sz = 1.0f;
                }
                w.style.icon_size = (sz > 360.0f) ? 360.0f : sz;
            }
        } else if (HudStrIEq(k, "spacing")) {
            float sp = w.style.item_spacing;
            if (ParseFiniteFloatToken(lex, &sp, "spacing", tok.line, tok.col)) {
                w.style.item_spacing = sp;
            }
        } else if (HudStrIEq(k, "show_icon")) {
            ParseBoolToken(lex, &w.style.show_icon, "show_icon", tok.line, tok.col);
        } else if (HudStrIEq(k, "show_label")) {
            ParseBoolToken(lex, &w.style.show_label, "show_label", tok.line, tok.col);
        } else if (HudStrIEq(k, "show_bar")) {
            ParseBoolToken(lex, &w.style.show_bar, "show_bar", tok.line, tok.col);
        } else if (HudStrIEq(k, "show_value")) {
            ParseBoolToken(lex, &w.style.show_value, "show_value", tok.line, tok.col);
        } else if (HudStrIEq(k, "numeric_sprites")) {
            ParseBoolToken(lex, &w.style.numeric_sprites, "numeric_sprites", tok.line, tok.col);
        } else if (HudStrIEq(k, "max_value")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "max_value", tok.line, tok.col)) {
                w.param_float[0] = v;
            }
        } else if (HudStrIEq(k, "digit_size")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "digit_size", tok.line, tok.col)) {
                w.param_float[1] = (v < 0.0f) ? 0.0f : v;
            }
        } else if (HudStrIEq(k, "bar_height")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "bar_height", tok.line, tok.col)) {
                w.param_float[2] = (v < 0.0f) ? 0.0f : v;
            }
        } else if (HudStrIEq(k, "bar_alpha")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "bar_alpha", tok.line, tok.col)) {
                if (v < 0.0f) v = 0.0f;
                if (v > 1.0f) v = 1.0f;
                w.param_float[3] = v;
            }
        } else if (HudStrIEq(k, "bar_texture") || HudStrIEq(k, "select_icon") ||
                   HudStrIEq(k, "bg_texture") || HudStrIEq(k, "texture") ||
                   HudStrIEq(k, "text")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, k, tok.line, tok.col)) {
                HudCopyTrunc(w.param_str, sizeof(w.param_str), v.text, v.line, v.col, k,
                             lex->log, lex->user);
            }
        } else if (HudStrIEq(k, "icon_side")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, "icon_side", tok.line, tok.col)) {
                if (HudStrIEq(v.text, "right") || std::strcmp(v.text, "1") == 0) {
                    w.param_int[0] |= 1;
                } else if (HudStrIEq(v.text, "left") || std::strcmp(v.text, "0") == 0) {
                    w.param_int[0] &= ~1;
                } else {
                    LexWarn(lex, v.line, v.col, "invalid icon_side '%s'", v.text);
                }
            }
        } else if (HudStrIEq(k, "value_white")) {
            bool b = false;
            if (ParseBoolToken(lex, &b, "value_white", tok.line, tok.col)) {
                if (b) w.param_int[0] |= 2;
                else   w.param_int[0] &= ~2;
            }
        } else if (HudStrIEq(k, "bar_solid")) {
            bool b = false;
            if (ParseBoolToken(lex, &b, "bar_solid", tok.line, tok.col)) {
                if (b) w.param_int[0] |= 4;
                else   w.param_int[0] &= ~4;
            }
        } else if (HudStrIEq(k, "overlay")) {
            bool b = false;
            if (ParseBoolToken(lex, &b, "overlay", tok.line, tok.col)) {
                w.param_int[0] = b ? 1 : 0;
            }
        } else if (HudStrIEq(k, "value_offset_x")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "value_offset_x", tok.line, tok.col)) {
                w.param_float[3] = v;
            }
        } else if (HudStrIEq(k, "value_offset_y")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "value_offset_y", tok.line, tok.col)) {
                w.param_float[2] = v;
            }
        } else if (HudStrIEq(k, "ammo_offset")) {
            float ox = w.param_float[0];
            float oy = w.param_float[1];
            if (ParseFiniteFloatToken(lex, &ox, "ammo_offset.x", tok.line, tok.col)) {
                w.param_float[0] = ox;
            }
            if (ParseFiniteFloatToken(lex, &oy, "ammo_offset.y", tok.line, tok.col)) {
                w.param_float[1] = oy;
            }
        } else if (HudStrIEq(k, "ammo_size")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "ammo_size", tok.line, tok.col)) {
                w.param_float[2] = (v < 0.0f) ? 0.0f : v;
            }
        } else if (HudStrIEq(k, "sublabel_size")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "sublabel_size", tok.line, tok.col)) {
                w.param_float[0] = (v < 0.0f) ? 0.0f : v;
            }
        } else if (HudStrIEq(k, "sublabel_offset")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "sublabel_offset", tok.line, tok.col)) {
                w.param_float[1] = v;
            }
        } else if (HudStrIEq(k, "score_mode")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, "score_mode", tok.line, tok.col)) {
                if (HudStrIEq(v.text, "own_enemy") || std::strcmp(v.text, "0") == 0) {
                    w.param_int[0] = 0;
                } else if (HudStrIEq(v.text, "spec") || std::strcmp(v.text, "1") == 0) {
                    w.param_int[0] = 1;
                } else if (HudStrIEq(v.text, "alpha_beta") || std::strcmp(v.text, "2") == 0) {
                    w.param_int[0] = 2;
                } else {
                    LexWarn(lex, v.line, v.col, "invalid score_mode '%s'", v.text);
                }
            }
        } else if (HudStrIEq(k, "enemy_alpha")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "enemy_alpha", tok.line, tok.col)) {
                if (v < 0.0f) v = 0.0f;
                if (v > 1.0f) v = 1.0f;
                w.param_float[0] = v;
            }
        } else if (HudStrIEq(k, "classic_mode")) {
            bool b = false;
            if (ParseBoolToken(lex, &b, "classic_mode", tok.line, tok.col)) {
                w.param_int[0] = b ? 1 : 0;
            }
        } else if (HudStrIEq(k, "status_slot")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, "status_slot", tok.line, tok.col)) {
                if (HudStrIEq(v.text, "combined") || std::strcmp(v.text, "0") == 0) {
                    w.param_int[0] = 0;
                } else if (HudStrIEq(v.text, "alpha") || std::strcmp(v.text, "1") == 0) {
                    w.param_int[0] = 1;
                } else if (HudStrIEq(v.text, "beta") || std::strcmp(v.text, "2") == 0) {
                    w.param_int[0] = 2;
                } else if (HudStrIEq(v.text, "center") || std::strcmp(v.text, "3") == 0) {
                    w.param_int[0] = 3;
                } else {
                    LexWarn(lex, v.line, v.col, "invalid status_slot '%s'", v.text);
                }
            }
        } else if (HudStrIEq(k, "fullscreen")) {
            bool b = false;
            if (ParseBoolToken(lex, &b, "fullscreen", tok.line, tok.col)) {
                w.param_int[0] = b ? 1 : 0;
            }
        } else if (HudStrIEq(k, "show_players")) {
            bool b = false;
            if (ParseBoolToken(lex, &b, "show_players", tok.line, tok.col)) {
                w.param_int[0] = b ? 1 : 0;
            }
        } else if (HudStrIEq(k, "show_items")) {
            bool b = false;
            if (ParseBoolToken(lex, &b, "show_items", tok.line, tok.col)) {
                w.param_int[1] = b ? 1 : 0;
            }
        } else if (HudStrIEq(k, "rotation")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "rotation", tok.line, tok.col)) {
                w.param_float[0] = v;
            }
        } else if (HudStrIEq(k, "static_value")) {
            float v = 0.0f;
            if (ParseFiniteFloatToken(lex, &v, "static_value", tok.line, tok.col)) {
                w.param_float[1] = v;
            }
        } else if (HudStrIEq(k, "stat")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, "stat", tok.line, tok.col)) {
                hud_rule_stat_t st_id = HUD_STAT_NONE;
                if (HudRuleStatFromName(v.text, &st_id)) {
                    w.param_int[0] = (std::int32_t)st_id;
                } else {
                    LexWarn(lex, v.line, v.col, "unknown stat '%s'", v.text);
                }
            }
        } else if (HudStrIEq(k, "param_int")) {
            int idx = -1;
            int val = 0;
            if (ParseIntToken(lex, &idx, "param_int.idx", tok.line, tok.col) &&
                ParseIntToken(lex, &val, "param_int.val", tok.line, tok.col)) {
                if (idx >= 0 && idx < 4) {
                    w.param_int[idx] = val;
                } else {
                    LexWarn(lex, tok.line, tok.col, "param_int index %d out of range [0..3]", idx);
                }
            }
        } else if (HudStrIEq(k, "param_float")) {
            int idx = -1;
            float val = 0.0f;
            if (ParseIntToken(lex, &idx, "param_float.idx", tok.line, tok.col) &&
                ParseFiniteFloatToken(lex, &val, "param_float.val", tok.line, tok.col)) {
                if (idx >= 0 && idx < 4) {
                    w.param_float[idx] = val;
                } else {
                    LexWarn(lex, tok.line, tok.col, "param_float index %d out of range [0..3]", idx);
                }
            }
        } else if (HudStrIEq(k, "param_str")) {
            hud_token_t v;
            if (ConsumeValueToken(lex, &v, "param_str", tok.line, tok.col)) {
                HudCopyTrunc(w.param_str, sizeof(w.param_str), v.text, v.line, v.col, "param_str",
                             lex->log, lex->user);
            }
        } else if (HudStrIEq(k, "rule")) {
            if (!ParseRuleBlock(lex, &w, tok.line)) {
                return false;
            }
        } else {
            LexWarn(lex, tok.line, tok.col, "unknown widget key '%s'", k);
            if (!SkipUnknownStatement(lex, tok.line)) {
                return false;
            }
        }
    }

    profile->widgets[profile->num_widgets++] = w;
    return true;
}

// ---------------------------------------------------------------------------
// Serializer helpers
// ---------------------------------------------------------------------------

struct hud_writer_t {
    char *buf;
    std::size_t cap;
    std::size_t len;
};

void WriteRaw(hud_writer_t *w, const char *s, std::size_t n)
{
    if (w->buf && w->len < w->cap) {
        const std::size_t avail = w->cap - 1 - w->len;
        const std::size_t copy_n = (n < avail) ? n : avail;
        if (copy_n > 0) {
            std::memcpy(w->buf + w->len, s, copy_n);
        }
    }
    w->len += n;
}

void WriteStr(hud_writer_t *w, const char *s)
{
    if (s) {
        WriteRaw(w, s, std::strlen(s));
    }
}

void WriteFmt(hud_writer_t *w, const char *fmt, ...)
{
    char tmp[512];
    va_list args;
    va_start(args, fmt);
    const int n = std::vsnprintf(tmp, sizeof(tmp), fmt, args);
    va_end(args);
    if (n > 0) {
        const std::size_t actual = ((std::size_t)n < sizeof(tmp)) ? (std::size_t)n : (sizeof(tmp) - 1);
        WriteRaw(w, tmp, actual);
    }
}

void FormatFloatClean(char *out, std::size_t cap, float v)
{
    if (!std::isfinite(v)) {
        std::snprintf(out, cap, "0");
        return;
    }
    if (std::fabs(v) < 1e-6f) {
        std::snprintf(out, cap, "0");
        return;
    }
    if (std::fabs(v) >= 1e7f) {
        std::snprintf(out, cap, "%.7g", (double)v);
        return;
    }
    std::snprintf(out, cap, "%.6f", (double)v);
    std::size_t n = std::strlen(out);
    if (std::strchr(out, '.') != nullptr) {
        while (n > 0 && out[n - 1] == '0') {
            --n;
        }
        if (n > 0 && out[n - 1] == '.') {
            --n;
        }
        out[n] = '\0';
    }
}

void WriteFloat(hud_writer_t *w, float v)
{
    char tmp[64];
    FormatFloatClean(tmp, sizeof(tmp), v);
    WriteStr(w, tmp);
}

void WriteDim(hud_writer_t *w, hud_dim_t d)
{
    WriteFloat(w, d.value);
    if (d.unit == HUD_UNIT_PCT) {
        WriteStr(w, "%");
    } else if (d.unit == HUD_UNIT_PX) {
        WriteStr(w, "px");
    }
}

void WriteColor4(hud_writer_t *w, const float c[4])
{
    WriteFloat(w, c[0]);
    WriteStr(w, " ");
    WriteFloat(w, c[1]);
    WriteStr(w, " ");
    WriteFloat(w, c[2]);
    WriteStr(w, " ");
    WriteFloat(w, c[3]);
}

void WriteQuoted(hud_writer_t *w, const char *s)
{
    WriteStr(w, "\"");
    if (s) {
        for (const char *p = s; *p != '\0'; ++p) {
            if (*p == '"' || *p == '\\') {
                WriteStr(w, "\\");
                WriteRaw(w, p, 1);
            } else if (*p == '\n') {
                WriteStr(w, "\\n");
            } else if (*p == '\t') {
                WriteStr(w, "\\t");
            } else if (*p == '\r') {
                WriteStr(w, "\\r");
            } else {
                WriteRaw(w, p, 1);
            }
        }
    }
    WriteStr(w, "\"");
}

bool IsSimpleIdent(const char *s)
{
    if (!s || s[0] == '\0') {
        return false;
    }
    for (const char *p = s; *p != '\0'; ++p) {
        const char c = *p;
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

void WriteIdentOrQuoted(hud_writer_t *w, const char *s)
{
    if (IsSimpleIdent(s)) {
        WriteStr(w, s);
    } else {
        WriteQuoted(w, s ? s : "");
    }
}

const char *AnchorHToStr(hud_anchor_h_t h)
{
    switch (h) {
    case HUD_ANCHOR_CENTER: return "center";
    case HUD_ANCHOR_RIGHT:  return "right";
    case HUD_ANCHOR_LEFT:
    default:                return "left";
    }
}

const char *AnchorVToStr(hud_anchor_v_t v)
{
    switch (v) {
    case HUD_ANCHOR_MIDDLE: return "middle";
    case HUD_ANCHOR_BOTTOM: return "bottom";
    case HUD_ANCHOR_TOP:
    default:                return "top";
    }
}

const char *RuleOpToStr(hud_rule_op_t op)
{
    switch (op) {
    case RULE_LT: return "<";
    case RULE_LE: return "<=";
    case RULE_GT: return ">";
    case RULE_GE: return ">=";
    case RULE_EQ: return "==";
    case RULE_NE: return "!=";
    default:      return "==";
    }
}

bool FloatEq(float a, float b)
{
    return std::fabs(a - b) <= 1e-5f;
}

bool DimEq(hud_dim_t a, hud_dim_t b)
{
    return a.unit == b.unit && FloatEq(a.value, b.value);
}

bool ColorEq(const float a[4], const float b[4])
{
    return FloatEq(a[0], b[0]) && FloatEq(a[1], b[1]) &&
           FloatEq(a[2], b[2]) && FloatEq(a[3], b[3]);
}

} // namespace

bool HudIsNativeFormat(const char *buffer, std::size_t len)
{
    if (!buffer || len == 0) {
        return false;
    }
    if (std::memchr(buffer, '\0', len) != nullptr) {
        return false;
    }

    std::size_t pos = 0;
    if (len >= 3 &&
        (unsigned char)buffer[0] == 0xEF &&
        (unsigned char)buffer[1] == 0xBB &&
        (unsigned char)buffer[2] == 0xBF) {
        pos = 3;
    }

    while (pos < len) {
        if (HudIsSpace(buffer[pos])) {
            ++pos;
            continue;
        }
        if (buffer[pos] == '/' && pos + 1 < len) {
            if (buffer[pos + 1] == '/') {
                pos += 2;
                while (pos < len && buffer[pos] != '\n') {
                    ++pos;
                }
                continue;
            }
            if (buffer[pos + 1] == '*') {
                pos += 2;
                bool closed = false;
                while (pos + 1 < len) {
                    if (buffer[pos] == '*' && buffer[pos + 1] == '/') {
                        pos += 2;
                        closed = true;
                        break;
                    }
                    ++pos;
                }
                if (!closed) {
                    return false;
                }
                continue;
            }
        }
        break;
    }

    if (pos + 3 >= len) {
        return false;
    }
    if (buffer[pos] != 'h' || buffer[pos + 1] != 'u' || buffer[pos + 2] != 'd') {
        return false;
    }
    const char after = buffer[pos + 3];
    return HudIsSpace(after) || after == '"' || after == '{';
}

bool HudParseProfile(const char *buffer, std::size_t len, hud_profile_t *out_profile,
                     hud_log_fn log, void *user)
{
    if (!buffer || !out_profile) {
        return false;
    }

    HudProfileInitEmpty(out_profile);

    hud_lexer_t lex;
    LexInit(&lex, buffer, len, log, user);

    const hud_token_t header = LexNext(&lex);
    if (header.type != TOK_WORD || std::strcmp(header.text, "hud") != 0) {
        LexWarn(&lex, header.line, header.col, "expected 'hud' root block");
        return false;
    }

    if (LexPeek(&lex).type == TOK_STRING) {
        const hud_token_t name_tok = LexNext(&lex);
        HudCopyTrunc(out_profile->name, sizeof(out_profile->name), name_tok.text,
                     name_tok.line, name_tok.col, "hud.name", log, user);
    }

    const hud_token_t root_lbrace = LexNext(&lex);
    if (root_lbrace.type != TOK_LBRACE) {
        LexWarn(&lex, root_lbrace.line, root_lbrace.col, "expected '{' after 'hud'");
        return false;
    }

    while (true) {
        const hud_token_t tok = LexNext(&lex);
        if (tok.type == TOK_EOF) {
            LexWarn(&lex, root_lbrace.line, root_lbrace.col, "unclosed 'hud' '{' block");
            return false;
        }
        if (tok.type == TOK_RBRACE) {
            break;
        }
        if (tok.type == TOK_SEMI) {
            continue;
        }
        if (tok.type != TOK_WORD) {
            LexWarn(&lex, tok.line, tok.col, "unexpected token '%s' in hud block", tok.text);
            if (!SkipUnknownStatement(&lex, tok.line)) {
                return false;
            }
            continue;
        }

        const char *k = tok.text;
        if (HudStrIEq(k, "author")) {
            hud_token_t v;
            if (ConsumeValueToken(&lex, &v, "author", tok.line, tok.col)) {
                HudCopyTrunc(out_profile->author, sizeof(out_profile->author), v.text,
                             v.line, v.col, "author", log, user);
            }
        } else if (HudStrIEq(k, "scale")) {
            float sc = out_profile->scale;
            if (ParseFiniteFloatToken(&lex, &sc, "scale", tok.line, tok.col)) {
                if (!(sc > 0.0f)) {
                    LexWarn(&lex, tok.line, tok.col, "scale <= 0 reset to 1.0");
                } else {
                    out_profile->scale = (sc > 8.0f) ? 8.0f : sc;
                }
            }
        } else if (HudStrIEq(k, "safe_aspect")) {
            ParseAspectRatio(&lex, &out_profile->safe_aspect_max, tok.line, tok.col);
        } else if (HudStrIEq(k, "safe_margin")) {
            float m = out_profile->safe_margin;
            if (ParseFiniteFloatToken(&lex, &m, "safe_margin", tok.line, tok.col)) {
                if (m < 0.0f) {
                    LexWarn(&lex, tok.line, tok.col, "negative safe_margin clamped to 0");
                    m = 0.0f;
                }
                out_profile->safe_margin = (m > 180.0f) ? 180.0f : m;
            }
        } else if (HudStrIEq(k, "grid")) {
            float g = out_profile->editor_grid_size;
            if (ParseFiniteFloatToken(&lex, &g, "grid", tok.line, tok.col)) {
                if (!(g > 0.0f)) {
                    LexWarn(&lex, tok.line, tok.col, "grid <= 0 reset to 2.0");
                } else {
                    out_profile->editor_grid_size = (g > 64.0f) ? 64.0f : g;
                }
            }
        } else if (HudStrIEq(k, "widget")) {
            if (!ParseWidgetBlock(&lex, out_profile)) {
                return false;
            }
        } else {
            LexWarn(&lex, tok.line, tok.col, "unknown hud key '%s'", k);
            if (!SkipUnknownStatement(&lex, tok.line)) {
                return false;
            }
        }
    }

    if (lex.fatal_error) {
        return false;
    }

    HudResolveParents(out_profile, log, user);
    return true;
}

bool HudFormatProfile(const hud_profile_t *profile, char *out_buf, std::size_t out_cap,
                      std::size_t *out_len)
{
    if (!profile) {
        if (out_len) {
            *out_len = 0;
        }
        return false;
    }

    hud_writer_t w;
    w.buf = out_buf;
    w.cap = out_cap;
    w.len = 0;
    if (w.buf && w.cap > 0) {
        w.buf[0] = '\0';
    }

    WriteStr(&w, "hud ");
    WriteQuoted(&w, profile->name);
    WriteStr(&w, "\n{\n");

    if (profile->author[0] != '\0') {
        WriteStr(&w, "    author      ");
        WriteQuoted(&w, profile->author);
        WriteStr(&w, "\n");
    }
    WriteStr(&w, "    scale       ");
    WriteFloat(&w, profile->scale);
    WriteStr(&w, "\n");

    WriteStr(&w, "    safe_aspect ");
    if (profile->safe_aspect_max <= 0.0f) {
        WriteStr(&w, "0");
    } else if (FloatEq(profile->safe_aspect_max, 16.0f / 9.0f)) {
        WriteStr(&w, "16:9");
    } else if (FloatEq(profile->safe_aspect_max, 21.0f / 9.0f)) {
        WriteStr(&w, "21:9");
    } else if (FloatEq(profile->safe_aspect_max, 16.0f / 10.0f)) {
        WriteStr(&w, "16:10");
    } else if (FloatEq(profile->safe_aspect_max, 4.0f / 3.0f)) {
        WriteStr(&w, "4:3");
    } else {
        WriteFloat(&w, profile->safe_aspect_max);
    }
    WriteStr(&w, "\n");

    WriteStr(&w, "    safe_margin ");
    WriteFloat(&w, profile->safe_margin);
    WriteStr(&w, "\n");

    WriteStr(&w, "    grid        ");
    WriteFloat(&w, profile->editor_grid_size);
    WriteStr(&w, "\n");

    const int n = (profile->num_widgets < 0) ? 0 :
                  ((profile->num_widgets > HUD_MAX_WIDGETS) ? HUD_MAX_WIDGETS : profile->num_widgets);

    for (int i = 0; i < n; ++i) {
        const hud_widget_t &wg = profile->widgets[i];
        hud_widget_t def;
        HudWidgetInitDefault(&def, wg.type);

        WriteStr(&w, "\n    widget ");
        WriteIdentOrQuoted(&w, wg.id[0] != '\0' ? wg.id : "widget");
        WriteStr(&w, "\n    {\n");

        WriteFmt(&w, "        type            %s\n", HudWidgetTypeToName(wg.type));

        if (wg.parent_id[0] != '\0') {
            WriteStr(&w, "        parent          ");
            WriteIdentOrQuoted(&w, wg.parent_id);
            WriteStr(&w, "\n");
        }
        if (wg.enabled != def.enabled) {
            WriteFmt(&w, "        enabled         %d\n", wg.enabled ? 1 : 0);
        }
        if (wg.locked != def.locked) {
            WriteFmt(&w, "        locked          %d\n", wg.locked ? 1 : 0);
        }
        if (wg.use_safe_area != def.use_safe_area) {
            WriteFmt(&w, "        safe_area       %d\n", wg.use_safe_area ? 1 : 0);
        }
        if (wg.inherit_vis != def.inherit_vis) {
            WriteFmt(&w, "        parent_vis      %d\n", wg.inherit_vis ? 1 : 0);
        }
        if (wg.z_order != def.z_order) {
            WriteFmt(&w, "        z_order         %d\n", (int)wg.z_order);
        }

        if (wg.anchor_h != def.anchor_h || wg.anchor_v != def.anchor_v) {
            WriteFmt(&w, "        anchor          %s %s\n",
                     AnchorHToStr(wg.anchor_h), AnchorVToStr(wg.anchor_v));
        }
        if (wg.pivot_h != def.pivot_h || wg.pivot_v != def.pivot_v) {
            WriteFmt(&w, "        pivot           %s %s\n",
                     AnchorHToStr(wg.pivot_h), AnchorVToStr(wg.pivot_v));
        }
        if (!DimEq(wg.x, def.x) || !DimEq(wg.y, def.y)) {
            WriteStr(&w, "        pos             ");
            WriteDim(&w, wg.x);
            WriteStr(&w, " ");
            WriteDim(&w, wg.y);
            WriteStr(&w, "\n");
        }
        if (!DimEq(wg.w, def.w) || !DimEq(wg.h, def.h)) {
            WriteStr(&w, "        size            ");
            WriteDim(&w, wg.w);
            WriteStr(&w, " ");
            WriteDim(&w, wg.h);
            WriteStr(&w, "\n");
        }

        if (wg.vis_viewer_any != 0u || wg.vis_gametype_any != 0u ||
            wg.vis_state_all != 0u || wg.vis_forbid != 0u) {
            WriteStr(&w, "        vis            ");
            for (std::size_t t = 0; t < sizeof(kVisTokens) / sizeof(kVisTokens[0]); ++t) {
                const std::uint32_t bit = kVisTokens[t].bit;
                const int cat = kVisTokens[t].category;
                const bool pos = (cat == 0 && (wg.vis_viewer_any & bit) != 0u) ||
                                 (cat == 1 && (wg.vis_gametype_any & bit) != 0u) ||
                                 (cat == 2 && (wg.vis_state_all & bit) != 0u);
                if (pos) {
                    WriteStr(&w, " ");
                    WriteStr(&w, kVisTokens[t].name);
                }
            }
            for (std::size_t t = 0; t < sizeof(kVisTokens) / sizeof(kVisTokens[0]); ++t) {
                if ((wg.vis_forbid & kVisTokens[t].bit) != 0u) {
                    WriteStr(&w, " !");
                    WriteStr(&w, kVisTokens[t].name);
                }
            }
            WriteStr(&w, "\n");
        }

        const hud_style_t &st = wg.style;
        const hud_style_t &dst = def.style;

        if (std::strcmp(st.font_family, dst.font_family) != 0 ||
            !FloatEq(st.font_size, dst.font_size) ||
            st.font_style != dst.font_style) {
            WriteStr(&w, "        font            ");
            WriteIdentOrQuoted(&w, st.font_family[0] != '\0' ? st.font_family : "default");
            WriteStr(&w, " ");
            WriteFloat(&w, st.font_size);
            if (st.font_style == HUD_FONT_BOLD) {
                WriteStr(&w, " bold");
            } else if (st.font_style == HUD_FONT_ITALIC) {
                WriteStr(&w, " italic");
            } else if (st.font_style == HUD_FONT_BOLD_ITALIC) {
                WriteStr(&w, " bold-italic");
            }
            WriteStr(&w, "\n");
        }
        if (st.text_shadow != dst.text_shadow) {
            WriteFmt(&w, "        text_shadow     %d\n", st.text_shadow ? 1 : 0);
        }
        if (!DimEq(st.shadow_offset, dst.shadow_offset)) {
            WriteStr(&w, "        shadow_offset   ");
            WriteDim(&w, st.shadow_offset);
            WriteStr(&w, "\n");
        }
        if (!ColorEq(st.shadow_color, dst.shadow_color)) {
            WriteStr(&w, "        shadow_color    ");
            WriteColor4(&w, st.shadow_color);
            WriteStr(&w, "\n");
        }
        if (!ColorEq(st.fg_color, dst.fg_color)) {
            WriteStr(&w, "        fg              ");
            WriteColor4(&w, st.fg_color);
            WriteStr(&w, "\n");
        }
        if (!ColorEq(st.accent_color, dst.accent_color)) {
            WriteStr(&w, "        accent          ");
            WriteColor4(&w, st.accent_color);
            WriteStr(&w, "\n");
        }
        if (!ColorEq(st.bg_color, dst.bg_color)) {
            WriteStr(&w, "        bg              ");
            WriteColor4(&w, st.bg_color);
            WriteStr(&w, "\n");
        }
        if (!ColorEq(st.border_color, dst.border_color)) {
            WriteStr(&w, "        border_color    ");
            WriteColor4(&w, st.border_color);
            WriteStr(&w, "\n");
        }
        if (!DimEq(st.border_width, dst.border_width)) {
            WriteStr(&w, "        border          ");
            WriteDim(&w, st.border_width);
            WriteStr(&w, "\n");
        }
        if (!DimEq(st.corner_radius, dst.corner_radius)) {
            WriteStr(&w, "        corner_radius   ");
            WriteDim(&w, st.corner_radius);
            WriteStr(&w, "\n");
        }
        if (!FloatEq(st.padding_x, dst.padding_x) || !FloatEq(st.padding_y, dst.padding_y)) {
            WriteStr(&w, "        padding         ");
            WriteFloat(&w, st.padding_x);
            WriteStr(&w, " ");
            WriteFloat(&w, st.padding_y);
            WriteStr(&w, "\n");
        }
        if (st.use_team_color != dst.use_team_color) {
            WriteFmt(&w, "        team_color      %d\n", st.use_team_color ? 1 : 0);
        }
        if (st.bar_mode != dst.bar_mode) {
            const char *bm = "none";
            if (st.bar_mode == HUD_BAR_HORIZONTAL) bm = "horizontal";
            else if (st.bar_mode == HUD_BAR_VERTICAL) bm = "vertical";
            else if (st.bar_mode == HUD_BAR_SEGMENTED) bm = "segmented";
            WriteFmt(&w, "        bar_mode        %s\n", bm);
        }
        {
            const int segs = (st.bar_segments == 0) ? 10 : static_cast<int>(st.bar_segments);
            const int dsegs = (dst.bar_segments == 0) ? 10 : static_cast<int>(dst.bar_segments);
            if (segs != dsegs) {
                WriteFmt(&w, "        bar_segments    %d\n", segs);
            }
        }
        if (!FloatEq(st.bar_segment_gap, dst.bar_segment_gap)) {
            WriteStr(&w, "        bar_segment_gap ");
            WriteFloat(&w, st.bar_segment_gap);
            WriteStr(&w, "\n");
        }
        if (st.layout_dir != dst.layout_dir) {
            WriteFmt(&w, "        layout          %s\n",
                     st.layout_dir == 1 ? "vertical" : "horizontal");
        }
        if (st.text_align != dst.text_align) {
            const char *ta = (st.text_align == 1) ? "center" : ((st.text_align == 2) ? "right" : "left");
            WriteFmt(&w, "        text_align      %s\n", ta);
        }
        if (st.text_valign != dst.text_valign) {
            const char *tv = (st.text_valign == 1) ? "top" : ((st.text_valign == 2) ? "bottom" : "middle");
            WriteFmt(&w, "        text_valign     %s\n", tv);
        }
        if (!FloatEq(st.icon_size, dst.icon_size)) {
            WriteStr(&w, "        icon_size       ");
            WriteFloat(&w, st.icon_size);
            WriteStr(&w, "\n");
        }
        if (!FloatEq(st.item_spacing, dst.item_spacing)) {
            WriteStr(&w, "        spacing         ");
            WriteFloat(&w, st.item_spacing);
            WriteStr(&w, "\n");
        }
        if (st.show_icon != dst.show_icon) {
            WriteFmt(&w, "        show_icon       %d\n", st.show_icon ? 1 : 0);
        }
        if (st.show_label != dst.show_label) {
            WriteFmt(&w, "        show_label      %d\n", st.show_label ? 1 : 0);
        }
        if (st.show_bar != dst.show_bar) {
            WriteFmt(&w, "        show_bar        %d\n", st.show_bar ? 1 : 0);
        }
        if (st.show_value != dst.show_value) {
            WriteFmt(&w, "        show_value      %d\n", st.show_value ? 1 : 0);
        }
        if (st.numeric_sprites != dst.numeric_sprites) {
            WriteFmt(&w, "        numeric_sprites %d\n", st.numeric_sprites ? 1 : 0);
        }

        bool int_handled[4] = { false, false, false, false };
        bool float_handled[4] = { false, false, false, false };
        bool str_handled = false;

        switch (wg.type) {
        case HUD_W_HEALTH:
        case HUD_W_ARMOR:
        case HUD_W_EFFECTIVE_HEALTH:
            if ((wg.param_int[0] & ~7) == 0) {
                int_handled[0] = true;
                if ((wg.param_int[0] & 1) != 0) {
                    WriteStr(&w, "        icon_side       right\n");
                }
                if ((wg.param_int[0] & 2) != 0) {
                    WriteStr(&w, "        value_white     1\n");
                }
                if ((wg.param_int[0] & 4) != 0) {
                    WriteStr(&w, "        bar_solid       1\n");
                }
            }
            if (!FloatEq(wg.param_float[0], def.param_float[0])) {
                WriteStr(&w, "        max_value       ");
                WriteFloat(&w, wg.param_float[0]);
                WriteStr(&w, "\n");
                float_handled[0] = true;
            }
            if (!FloatEq(wg.param_float[1], def.param_float[1])) {
                WriteStr(&w, "        digit_size      ");
                WriteFloat(&w, wg.param_float[1]);
                WriteStr(&w, "\n");
                float_handled[1] = true;
            }
            if (!FloatEq(wg.param_float[2], def.param_float[2])) {
                WriteStr(&w, "        bar_height      ");
                WriteFloat(&w, wg.param_float[2]);
                WriteStr(&w, "\n");
                float_handled[2] = true;
            }
            if (!FloatEq(wg.param_float[3], def.param_float[3])) {
                WriteStr(&w, "        bar_alpha       ");
                WriteFloat(&w, wg.param_float[3]);
                WriteStr(&w, "\n");
                float_handled[3] = true;
            }
            if (std::strcmp(wg.param_str, def.param_str) != 0) {
                WriteStr(&w, "        bar_texture     ");
                WriteQuoted(&w, wg.param_str);
                WriteStr(&w, "\n");
                str_handled = true;
            }
            break;

        case HUD_W_AMMO:
            if (wg.param_int[0] == 0 || wg.param_int[0] == 1) {
                int_handled[0] = true;
                if (wg.param_int[0] == 1) {
                    WriteStr(&w, "        overlay         1\n");
                }
            }
            if (!FloatEq(wg.param_float[0], def.param_float[0])) {
                WriteStr(&w, "        max_value       ");
                WriteFloat(&w, wg.param_float[0]);
                WriteStr(&w, "\n");
                float_handled[0] = true;
            }
            if (!FloatEq(wg.param_float[1], def.param_float[1])) {
                WriteStr(&w, "        digit_size      ");
                WriteFloat(&w, wg.param_float[1]);
                WriteStr(&w, "\n");
                float_handled[1] = true;
            }
            if (!FloatEq(wg.param_float[2], def.param_float[2])) {
                WriteStr(&w, "        value_offset_y  ");
                WriteFloat(&w, wg.param_float[2]);
                WriteStr(&w, "\n");
                float_handled[2] = true;
            }
            if (!FloatEq(wg.param_float[3], def.param_float[3])) {
                WriteStr(&w, "        value_offset_x  ");
                WriteFloat(&w, wg.param_float[3]);
                WriteStr(&w, "\n");
                float_handled[3] = true;
            }
            break;

        case HUD_W_WEAPON_BAR:
            if (!FloatEq(wg.param_float[0], def.param_float[0]) ||
                !FloatEq(wg.param_float[1], def.param_float[1])) {
                WriteStr(&w, "        ammo_offset     ");
                WriteFloat(&w, wg.param_float[0]);
                WriteStr(&w, " ");
                WriteFloat(&w, wg.param_float[1]);
                WriteStr(&w, "\n");
            }
            float_handled[0] = true;
            float_handled[1] = true;
            if (!FloatEq(wg.param_float[2], def.param_float[2])) {
                WriteStr(&w, "        ammo_size       ");
                WriteFloat(&w, wg.param_float[2]);
                WriteStr(&w, "\n");
                float_handled[2] = true;
            }
            if (std::strcmp(wg.param_str, def.param_str) != 0) {
                WriteStr(&w, "        select_icon     ");
                WriteQuoted(&w, wg.param_str);
                WriteStr(&w, "\n");
                str_handled = true;
            }
            break;

        case HUD_W_CLOCK:
            if (!FloatEq(wg.param_float[0], def.param_float[0])) {
                WriteStr(&w, "        sublabel_size   ");
                WriteFloat(&w, wg.param_float[0]);
                WriteStr(&w, "\n");
                float_handled[0] = true;
            }
            if (!FloatEq(wg.param_float[1], def.param_float[1])) {
                WriteStr(&w, "        sublabel_offset ");
                WriteFloat(&w, wg.param_float[1]);
                WriteStr(&w, "\n");
                float_handled[1] = true;
            }
            break;

        case HUD_W_SCORES_TEAM:
            if (wg.param_int[0] >= 0 && wg.param_int[0] <= 2) {
                int_handled[0] = true;
                if (wg.param_int[0] == 1) {
                    WriteStr(&w, "        score_mode      spec\n");
                } else if (wg.param_int[0] == 2) {
                    WriteStr(&w, "        score_mode      alpha_beta\n");
                }
            }
            if (!FloatEq(wg.param_float[0], def.param_float[0])) {
                WriteStr(&w, "        enemy_alpha     ");
                WriteFloat(&w, wg.param_float[0]);
                WriteStr(&w, "\n");
                float_handled[0] = true;
            }
            break;

        case HUD_W_SCORES_INDIVIDUAL:
            if (wg.param_int[0] == 0 || wg.param_int[0] == 1) {
                int_handled[0] = true;
                if (wg.param_int[0] == 1) {
                    WriteStr(&w, "        classic_mode    1\n");
                }
            }
            if (!FloatEq(wg.param_float[1], def.param_float[1])) {
                WriteStr(&w, "        digit_size      ");
                WriteFloat(&w, wg.param_float[1]);
                WriteStr(&w, "\n");
                float_handled[1] = true;
            }
            break;

        case HUD_W_TEAM_STATUS:
            if (wg.param_int[0] >= 0 && wg.param_int[0] <= 3) {
                int_handled[0] = true;
                if (wg.param_int[0] == 1) {
                    WriteStr(&w, "        status_slot     alpha\n");
                } else if (wg.param_int[0] == 2) {
                    WriteStr(&w, "        status_slot     beta\n");
                } else if (wg.param_int[0] == 3) {
                    WriteStr(&w, "        status_slot     center\n");
                }
            }
            break;

        case HUD_W_STRAFE:
            if (wg.param_int[0] == 0 || wg.param_int[0] == 1) {
                int_handled[0] = true;
                if (wg.param_int[0] == 1) {
                    WriteStr(&w, "        fullscreen      1\n");
                }
            }
            break;

        case HUD_W_MINIMAP:
            if (wg.param_int[0] == 0 || wg.param_int[0] == 1) {
                int_handled[0] = true;
                if (wg.param_int[0] == 1) {
                    WriteStr(&w, "        show_players    1\n");
                }
            }
            if (wg.param_int[1] == 0 || wg.param_int[1] == 1) {
                int_handled[1] = true;
                if (wg.param_int[1] == 1) {
                    WriteStr(&w, "        show_items      1\n");
                }
            }
            break;

        case HUD_W_SPEED:
            if (!FloatEq(wg.param_float[0], def.param_float[0])) {
                WriteStr(&w, "        max_value       ");
                WriteFloat(&w, wg.param_float[0]);
                WriteStr(&w, "\n");
                float_handled[0] = true;
            }
            break;

        case HUD_W_CHAT:
            if (std::strcmp(wg.param_str, def.param_str) != 0) {
                WriteStr(&w, "        bg_texture      ");
                WriteQuoted(&w, wg.param_str);
                WriteStr(&w, "\n");
                str_handled = true;
            }
            break;

        case HUD_W_CUSTOM_ICON:
            if (!FloatEq(wg.param_float[0], def.param_float[0])) {
                WriteStr(&w, "        rotation        ");
                WriteFloat(&w, wg.param_float[0]);
                WriteStr(&w, "\n");
                float_handled[0] = true;
            }
            if (std::strcmp(wg.param_str, def.param_str) != 0) {
                WriteStr(&w, "        texture         ");
                WriteQuoted(&w, wg.param_str);
                WriteStr(&w, "\n");
                str_handled = true;
            }
            break;

        case HUD_W_ZOOM:
            if (std::strcmp(wg.param_str, def.param_str) != 0) {
                WriteStr(&w, "        texture         ");
                WriteQuoted(&w, wg.param_str);
                WriteStr(&w, "\n");
                str_handled = true;
            }
            break;

        case HUD_W_CUSTOM_BOX:
            if (std::strcmp(wg.param_str, def.param_str) != 0) {
                WriteStr(&w, "        text            ");
                WriteQuoted(&w, wg.param_str);
                WriteStr(&w, "\n");
                str_handled = true;
            }
            break;

        case HUD_W_CUSTOM_TEXT:
            if (wg.param_int[0] > HUD_STAT_NONE && wg.param_int[0] < HUD_STAT_COUNT) {
                WriteFmt(&w, "        stat            %s\n",
                         HudRuleStatToName((hud_rule_stat_t)wg.param_int[0]));
                int_handled[0] = true;
            }
            if (std::strcmp(wg.param_str, def.param_str) != 0) {
                WriteStr(&w, "        text            ");
                WriteQuoted(&w, wg.param_str);
                WriteStr(&w, "\n");
                str_handled = true;
            }
            break;

        case HUD_W_CUSTOM_BAR:
            if (wg.param_int[0] > HUD_STAT_NONE && wg.param_int[0] < HUD_STAT_COUNT) {
                WriteFmt(&w, "        stat            %s\n",
                         HudRuleStatToName((hud_rule_stat_t)wg.param_int[0]));
                int_handled[0] = true;
            }
            if (!FloatEq(wg.param_float[0], def.param_float[0])) {
                WriteStr(&w, "        max_value       ");
                WriteFloat(&w, wg.param_float[0]);
                WriteStr(&w, "\n");
                float_handled[0] = true;
            }
            if (!FloatEq(wg.param_float[1], def.param_float[1])) {
                WriteStr(&w, "        static_value    ");
                WriteFloat(&w, wg.param_float[1]);
                WriteStr(&w, "\n");
                float_handled[1] = true;
            }
            break;

        default:
            break;
        }

        for (int p = 0; p < 4; ++p) {
            if (!int_handled[p] && wg.param_int[p] != def.param_int[p]) {
                WriteFmt(&w, "        param_int       %d %d\n", p, (int)wg.param_int[p]);
            }
        }
        for (int p = 0; p < 4; ++p) {
            if (!float_handled[p] && !FloatEq(wg.param_float[p], def.param_float[p])) {
                WriteFmt(&w, "        param_float     %d ", p);
                WriteFloat(&w, wg.param_float[p]);
                WriteStr(&w, "\n");
            }
        }
        if (!str_handled && std::strcmp(wg.param_str, def.param_str) != 0) {
            WriteStr(&w, "        param_str       ");
            WriteQuoted(&w, wg.param_str);
            WriteStr(&w, "\n");
        }

        const int nr = (st.num_rules < HUD_MAX_RULES) ? (int)st.num_rules : HUD_MAX_RULES;
        for (int r = 0; r < nr; ++r) {
            const hud_color_rule_t &rule = st.rules[r];
            WriteFmt(&w, "        rule %s %s ",
                     HudRuleStatToName(rule.stat_id), RuleOpToStr(rule.op));

            const char *item_tok = nullptr;
            if (rule.stat_id == HUD_STAT_PICKUP_ITEM &&
                std::isfinite(rule.threshold) &&
                rule.threshold >= -1e6f && rule.threshold <= 1e6f) {
                const std::int32_t tag = (std::int32_t)std::lroundf(rule.threshold);
                if (FloatEq(rule.threshold, (float)tag)) {
                    item_tok = HudItemTagToToken(tag);
                }
            }
            if (item_tok) {
                WriteStr(&w, item_tok);
            } else {
                WriteFloat(&w, rule.threshold);
            }

            WriteStr(&w, " {");
            bool any_field = false;
            if (rule.override_fg) {
                WriteStr(&w, " fg ");
                WriteColor4(&w, rule.fg_color);
                any_field = true;
            }
            if (rule.override_bg) {
                WriteStr(&w, any_field ? "; bg " : " bg ");
                WriteColor4(&w, rule.bg_color);
                any_field = true;
            }
            if (rule.pulse) {
                WriteStr(&w, any_field ? "; pulse 1" : " pulse 1");
                any_field = true;
            }
            WriteStr(&w, any_field ? " }\n" : "}\n");
        }

        WriteStr(&w, "    }\n");
    }

    WriteStr(&w, "}\n");

    if (out_len) {
        *out_len = w.len;
    }

    if (!out_buf || out_cap <= w.len) {
        return false;
    }

    out_buf[w.len] = '\0';
    return true;
}

bool HudValidateSaveName(const char *name, char *out_filename, std::size_t out_cap,
                         hud_log_fn log, void *user)
{
    auto fail = [&](const char *msg) -> bool {
        if (log) {
            log(msg, user);
        }
        if (out_filename && out_cap > 0) {
            out_filename[0] = '\0';
        }
        return false;
    };

    if (!name || name[0] == '\0') {
        return fail("HUD save name cannot be empty");
    }

    const std::size_t len = std::strlen(name);
    if (len > 54) {
        return fail("HUD save name exceeds 54 characters");
    }

    if (std::strstr(name, "..") != nullptr) {
        return fail("HUD save name cannot contain '..'");
    }

    for (std::size_t i = 0; i < len; ++i) {
        const char c = name[i];
        if (c == '/' || c == '\\') {
            return fail("HUD save name cannot contain path separators");
        }
        const bool ok = (c >= 'A' && c <= 'Z') ||
                        (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') ||
                        c == '_' || c == '-';
        if (!ok) {
            return fail("HUD save name must use only [A-Za-z0-9_-]");
        }
    }

    static const char *const kBuiltins[] = {
        "default", "spec", "adem", "classic", "default_touch"
    };
    for (std::size_t i = 0; i < sizeof(kBuiltins) / sizeof(kBuiltins[0]); ++i) {
        if (HudStrIEq(name, kBuiltins[i])) {
            return fail("Cannot overwrite built-in HUD profile name");
        }
    }

    if (!out_filename || out_cap < len + 5) {
        return fail("Output buffer too small for HUD filename");
    }

    std::memcpy(out_filename, name, len);
    std::memcpy(out_filename + len, ".hud", 5);
    return true;
}

const char *HudItemTagToToken(std::int32_t item_tag)
{
    for (std::size_t i = 0; i < sizeof(kItemTokens) / sizeof(kItemTokens[0]); ++i) {
        if (kItemTokens[i].tag == item_tag) {
            return kItemTokens[i].token;
        }
    }
    return nullptr;
}

bool HudItemTokenToTag(const char *token, std::int32_t *out_item_tag)
{
    if (!token) {
        return false;
    }
    for (std::size_t i = 0; i < sizeof(kItemTokens) / sizeof(kItemTokens[0]); ++i) {
        if (HudStrIEq(kItemTokens[i].token, token)) {
            if (out_item_tag) {
                *out_item_tag = kItemTokens[i].tag;
            }
            return true;
        }
    }
    return false;
}
