#include "hud_legacy_import.h"

#include "hud_editor_controls.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

static const int kMaxIncludeDepth = 8;
static const int kMaxCondDepth    = 16;
static const int kMaxExprDepth    = 32;
static const float kRefVidW       = 1920.0f;
static const float kRefVidH       = 1080.0f;
static const float kRefUnitPx     = 3.0f; // 1080 / 360

void CopyStrSafe(char *dst, std::size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    std::size_t i = 0;
    while (i + 1 < cap && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

bool StrIEq(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        if (std::tolower((unsigned char)*a) != std::tolower((unsigned char)*b)) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

bool StrContainsI(const char *hay, const char *needle)
{
    if (!hay || !needle || !needle[0]) return false;
    const std::size_t nlen = std::strlen(needle);
    for (const char *p = hay; *p != '\0'; ++p) {
        std::size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               std::tolower((unsigned char)p[i]) == std::tolower((unsigned char)needle[i])) {
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}

float ClampF(float v, float lo, float hi)
{
    if (!(v >= lo)) return lo;
    if (v > hi) return hi;
    return v;
}

int SafeBitwiseInt(float v)
{
    if (!std::isfinite(v)) return 0;
    if (v <= -1000000.0f) return -1000000;
    if (v >= 1000000.0f) return 1000000;
    return (int)v;
}

int SafeFloatToInt(float v, int lo, int hi)
{
    if (!std::isfinite(v)) return 0;
    const float clamped = ClampF(v, (float)lo, (float)hi);
    const long r = std::lroundf(clamped);
    if (r < (long)lo) return lo;
    if (r > (long)hi) return hi;
    return (int)r;
}

std::string ToLowerStr(const char *s)
{
    std::string out;
    if (!s) return out;
    for (const char *p = s; *p != '\0'; ++p) {
        out.push_back((char)std::tolower((unsigned char)*p));
    }
    return out;
}

bool IsSafeLegacyBaseName(const char *raw)
{
    if (!raw || !raw[0]) return false;
    std::size_t len = 0;
    while (raw[len] != '\0') {
        const unsigned char ch = (unsigned char)raw[len];
        if (ch < 0x20u || ch == 0x7fu || ch == '/' || ch == '\\' || ch == ':') {
            return false;
        }
        ++len;
        if (len > 118u) return false;
    }
    if (std::strcmp(raw, ".") == 0 || std::strcmp(raw, "..") == 0 ||
        std::strstr(raw, "..") != nullptr) {
        return false;
    }
    return true;
}

bool SanitizeLegacyRelPath(const char *raw, std::string *out_norm)
{
    if (!raw || !raw[0]) return false;
    if (raw[0] == '/') return false;
    std::string norm;
    std::string seg;
    std::size_t len = 0;
    for (const char *p = raw; *p != '\0'; ++p) {
        const unsigned char ch = (unsigned char)*p;
        if (ch < 0x20u || ch == 0x7fu || ch == '\\' || ch == ':') {
            return false;
        }
        ++len;
        if (len > 120u) return false;
        if (*p == '/') {
            if (seg.empty() || seg == "." || seg == "..") {
                return false;
            }
            if (!norm.empty()) norm.push_back('/');
            norm += seg;
            seg.clear();
        } else {
            seg.push_back(*p);
        }
    }
    if (seg.empty() || seg == "." || seg == "..") {
        return false;
    }
    if (!norm.empty()) norm.push_back('/');
    norm += seg;
    if (out_norm) *out_norm = norm;
    return true;
}

bool LookupLegacyConstant(const char *name, float *out_val)
{
    struct const_entry_t { const char *name; float val; };
    static const const_entry_t kConsts[] = {
        { "NOTSET",                -9999.0f },
        { "TEAM_SPECTATOR",        0.0f },
        { "TEAM_PLAYERS",          1.0f },
        { "TEAM_ALPHA",            2.0f },
        { "TEAM_BETA",             3.0f },
        { "LEFT",                  1.0f },
        { "CENTER",                2.0f },
        { "RIGHT",                 3.0f },
        { "TOP",                   1.0f },
        { "MIDDLE",                2.0f },
        { "BOTTOM",                3.0f },
        { "WIDTH",                 800.0f },
        { "HEIGHT",                600.0f },
        { "DEFAULTSCALE",          0.0f },
        { "NOSCALE",               1.0f },
        { "SCALEBYWIDTH",          2.0f },
        { "SCALEBYHEIGHT",         3.0f },
        { "MATCH_STATE_NONE",      0.0f },
        { "MATCH_STATE_WARMUP",    1.0f },
        { "MATCH_STATE_COUNTDOWN", 2.0f },
        { "MATCH_STATE_PLAYTIME",  3.0f },
        { "MATCH_STATE_POSTMATCH", 4.0f },
        { "MATCH_STATE_WAITEXIT",  5.0f },
        { "WEAP_GUNBLADE",         1.0f },
        { "WEAP_MACHINEGUN",       2.0f },
        { "WEAP_RIOTGUN",          3.0f },
        { "WEAP_GRENADELAUNCHER",  4.0f },
        { "WEAP_ROCKETLAUNCHER",   5.0f },
        { "WEAP_PLASMAGUN",        6.0f },
        { "WEAP_LASERGUN",         7.0f },
        { "WEAP_ELECTROBOLT",      8.0f },
        { "WEAP_INSTAGUN",         9.0f },
        { "NOGUN",                 0.0f },
        { "GUN",                   1.0f },
        { "ITEM_RED_ARMOR",        (float)HUD_ITEM_ARMOR_RA },
        { "ITEM_YELLOW_ARMOR",     (float)HUD_ITEM_ARMOR_YA },
        { "ITEM_GREEN_ARMOR",      (float)HUD_ITEM_ARMOR_GA },
        { "ITEM_MEGA_HEALTH",      (float)HUD_ITEM_HEALTH_MEGA },
        { "ITEM_ULTRA_HEALTH",     (float)HUD_ITEM_HEALTH_ULTRA },
        { "ITEM_QUAD",             (float)HUD_ITEM_POWERUP_QUAD },
        { "ITEM_WARSHELL",         (float)HUD_ITEM_POWERUP_SHELL },
        { "ITEM_REGEN",            (float)HUD_ITEM_POWERUP_REGEN }
    };
    for (std::size_t i = 0; i < sizeof(kConsts) / sizeof(kConsts[0]); ++i) {
        if (StrIEq(name, kConsts[i].name)) {
            if (out_val) *out_val = kConsts[i].val;
            return true;
        }
    }
    return false;
}

bool LookupLegacyVarStatic(const char *name, float *out_val)
{
    if (StrIEq(name, "VIDWIDTH"))  { if (out_val) *out_val = kRefVidW; return true; }
    if (StrIEq(name, "VIDHEIGHT")) { if (out_val) *out_val = kRefVidH; return true; }
    if (StrIEq(name, "HEALTH"))    { if (out_val) *out_val = 100.0f; return true; }
    if (StrIEq(name, "ARMOR"))     { if (out_val) *out_val = 100.0f; return true; }
    if (StrIEq(name, "AMMO"))      { if (out_val) *out_val = 12.0f; return true; }
    if (StrIEq(name, "LOW_AMMO"))  { if (out_val) *out_val = 5.0f; return true; }
    return false;
}

struct expr_val_t {
    float num;
    std::string var_sym; // primary %VAR symbol encountered (uppercase), if any
    bool has_num;
};

struct expr_parser_t {
    const std::vector<std::string> &toks;
    std::size_t pos;
    std::string first_var;

    bool IsOp(const std::string &s) const
    {
        return s == "+" || s == "-" || s == "*" || s == "/" || s == "&" || s == "|";
    }

    float ParsePrimary(int depth)
    {
        if (depth >= kMaxExprDepth || pos >= toks.size()) return 0.0f;
        const std::string &t = toks[pos];
        if (t == "(") {
            ++pos;
            const float v = ParseAddSub(depth + 1);
            if (pos < toks.size() && toks[pos] == ")") ++pos;
            return v;
        }
        if (t == "-") {
            ++pos;
            return -ParsePrimary(depth + 1);
        }
        if (t == "+") {
            ++pos;
            return ParsePrimary(depth + 1);
        }
        ++pos;
        if (!t.empty() && t[0] == '#') {
            float v = 0.0f;
            if (LookupLegacyConstant(t.c_str() + 1, &v)) return v;
            return 0.0f;
        }
        if (!t.empty() && t[0] == '%') {
            std::string up;
            for (std::size_t i = 1; i < t.size(); ++i) {
                up.push_back((char)std::toupper((unsigned char)t[i]));
            }
            if (first_var.empty() && up != "VIDWIDTH" && up != "VIDHEIGHT") {
                first_var = up;
            }
            float v = 0.0f;
            if (LookupLegacyVarStatic(up.c_str(), &v)) return v;
            return 0.0f;
        }
        char *endp = nullptr;
        const float v = (float)std::strtod(t.c_str(), &endp);
        return (endp != t.c_str() && std::isfinite(v)) ? v : 0.0f;
    }

    float ParseMulDiv(int depth)
    {
        if (depth >= kMaxExprDepth) return 0.0f;
        float lhs = ParsePrimary(depth + 1);
        while (pos < toks.size() && (toks[pos] == "*" || toks[pos] == "/")) {
            const std::string op = toks[pos++];
            const float rhs = ParsePrimary(depth + 1);
            if (op == "*") lhs *= rhs;
            else if (std::fabs(rhs) > 1e-6f) lhs /= rhs;
        }
        return lhs;
    }

    float ParseAddSub(int depth)
    {
        if (depth >= kMaxExprDepth) return 0.0f;
        float lhs = ParseMulDiv(depth + 1);
        while (pos < toks.size() && (toks[pos] == "+" || toks[pos] == "-" || toks[pos] == "&" || toks[pos] == "|")) {
            const std::string op = toks[pos++];
            const float rhs = ParseMulDiv(depth + 1);
            if (op == "+") lhs += rhs;
            else if (op == "-") lhs -= rhs;
            else if (op == "&") lhs = (float)(SafeBitwiseInt(lhs) & SafeBitwiseInt(rhs));
            else if (op == "|") lhs = (float)(SafeBitwiseInt(lhs) | SafeBitwiseInt(rhs));
        }
        return lhs;
    }
};

// Splits a command's argument list into comma/operator-grouped expressions.
// In legacy Warfork scripts, arguments can be separated by commas OR whitespace when not
// connected by binary operators (+ - * / & |).
void SplitLegacyArgs(const std::vector<std::string> &raw_toks,
                     std::vector<std::vector<std::string> > *out_args)
{
    out_args->clear();
    auto isBinOp = [](const std::string &s) -> bool {
        return s == "+" || s == "-" || s == "*" || s == "/" || s == "&" || s == "|";
    };

    std::vector<std::string> cur;
    int paren_depth = 0;
    for (std::size_t i = 0; i < raw_toks.size(); ++i) {
        const std::string &t = raw_toks[i];
        if (t == "," && paren_depth == 0) {
            if (!cur.empty()) {
                out_args->push_back(cur);
                cur.clear();
            }
            continue;
        }
        if (t == "(") {
            ++paren_depth;
            cur.push_back(t);
            continue;
        }
        if (t == ")") {
            if (paren_depth > 0) --paren_depth;
            cur.push_back(t);
            continue;
        }
        if (paren_depth == 0 && !cur.empty()) {
            const std::string &prev = cur.back();
            // Start a new argument if neither previous nor current token is a binary operator
            if (!isBinOp(prev) && !isBinOp(t) && prev != "(") {
                out_args->push_back(cur);
                cur.clear();
            }
        }
        cur.push_back(t);
    }
    if (!cur.empty()) {
        out_args->push_back(cur);
    }
}

expr_val_t EvalExprTokens(const std::vector<std::string> &toks)
{
    expr_val_t out;
    out.num = 0.0f;
    out.has_num = false;
    if (toks.empty()) return out;
    expr_parser_t p = { toks, 0, "" };
    const float val = p.ParseAddSub(0);
    out.var_sym = p.first_var;
    if (std::isfinite(val)) {
        out.num = val;
        out.has_num = true;
    } else {
        out.num = 0.0f;
        out.has_num = false;
    }
    return out;
}

std::string JoinTokens(const std::vector<std::string> &toks)
{
    std::string s;
    for (std::size_t i = 0; i < toks.size(); ++i) {
        if (i > 0) s.push_back(' ');
        s += toks[i];
    }
    return s;
}

// Tokenize one logical line/command (preserving quoted strings, separating operators & commas).
void TokenizeCommand(const std::string &line, std::vector<std::string> *out_toks)
{
    out_toks->clear();
    const std::size_t n = line.size();
    std::size_t i = 0;
    while (i < n) {
        while (i < n && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) ++i;
        if (i >= n) break;

        if (line[i] == '"') {
            ++i;
            std::string q;
            while (i < n && line[i] != '"') {
                q.push_back(line[i++]);
            }
            if (i < n && line[i] == '"') ++i;
            out_toks->push_back(q);
            continue;
        }

        // Two-char comparison operators
        if (i + 1 < n) {
            const char c0 = line[i];
            const char c1 = line[i + 1];
            if ((c0 == '=' && c1 == '=') || (c0 == '!' && c1 == '=') ||
                (c0 == '<' && c1 == '=') || (c0 == '>' && c1 == '=')) {
                out_toks->push_back(line.substr(i, 2));
                i += 2;
                continue;
            }
        }

        const char c = line[i];
        if (c == ',' || c == '(' || c == ')' || c == '+' || c == '/' ||
            c == '&' || c == '|' || c == '<' || c == '>' ||
            (c == '*' && !(i + 1 < n && std::isalpha((unsigned char)line[i + 1])))) {
            out_toks->push_back(std::string(1, c));
            ++i;
            continue;
        }

        // Handle '-' carefully: negative number literal vs binary minus
        if (c == '-') {
            const bool prev_is_ws = (i > 0 && (line[i - 1] == ' ' || line[i - 1] == '\t'));
            const bool next_is_num = (i + 1 < n && (std::isdigit((unsigned char)line[i + 1]) || line[i + 1] == '.'));
            if (prev_is_ws && next_is_num && !out_toks->empty()) {
                std::size_t start = i++;
                while (i < n && (std::isdigit((unsigned char)line[i]) || line[i] == '.')) ++i;
                out_toks->push_back(line.substr(start, i - start));
                continue;
            }
            const bool prev_is_val = !out_toks->empty() &&
                                     out_toks->back() != "," && out_toks->back() != "(" &&
                                     out_toks->back() != "+" && out_toks->back() != "-" &&
                                     out_toks->back() != "*" && out_toks->back() != "/" &&
                                     out_toks->back() != "==" && out_toks->back() != "!=" &&
                                     out_toks->back() != "<" && out_toks->back() != "<=" &&
                                     out_toks->back() != ">" && out_toks->back() != ">=" &&
                                     out_toks->size() > 1;
            if (prev_is_val) {
                out_toks->push_back("-");
                ++i;
                continue;
            }
            if (next_is_num) {
                std::size_t start = i++;
                while (i < n && (std::isdigit((unsigned char)line[i]) || line[i] == '.')) ++i;
                out_toks->push_back(line.substr(start, i - start));
                continue;
            }
            out_toks->push_back("-");
            ++i;
            continue;
        }

        std::size_t start = i;
        while (i < n) {
            const char ch = line[i];
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == ',' || ch == '(' || ch == ')' ||
                ch == '+' || (ch == '*' && i > start) || ch == '&' || ch == '|' || ch == '<' || ch == '>' ||
                ch == '=' || ch == '!' || ch == '"') {
                break;
            }
            // Don't split paths like gfx/2d/progressbar or hyphenated identifiers like bold-italic
            if (ch == '/' && !out_toks->empty() &&
                (StrIEq(out_toks->front().c_str(), "setCursor") ||
                 StrIEq(out_toks->front().c_str(), "moveCursor") ||
                 StrIEq(out_toks->front().c_str(), "setSize") ||
                 StrIEq(out_toks->front().c_str(), "setWidth") ||
                 StrIEq(out_toks->front().c_str(), "setHeight") ||
                 StrIEq(out_toks->front().c_str(), "setColor") ||
                 StrIEq(out_toks->front().c_str(), "drawBar") ||
                 StrIEq(out_toks->front().c_str(), "drawPicBar") ||
                 StrIEq(out_toks->front().c_str(), "drawNum") ||
                 StrIEq(out_toks->front().c_str(), "drawWeaponIcons") ||
                 StrIEq(out_toks->front().c_str(), "drawWeaponStrongAmmo") ||
                 StrIEq(out_toks->front().c_str(), "drawWeaponWeakAmmo"))) {
                // Only split '/' when it's surrounded by spaces or part of an arithmetic expression
                const std::string cur_seg = line.substr(start, i - start);
                if (!cur_seg.empty() && (cur_seg[0] == '%' || cur_seg[0] == '#' || std::isdigit((unsigned char)cur_seg[0]))) {
                    break;
                }
            }
            ++i;
        }
        if (i > start) {
            out_toks->push_back(line.substr(start, i - start));
        } else {
            ++i;
        }
    }
}

struct legacy_cond_t {
    std::uint32_t vis_viewer_any;
    std::uint32_t vis_gametype_any;
    std::uint32_t vis_state_all;
    std::uint32_t vis_forbid;

    bool is_stat_rule;
    hud_rule_stat_t rule_stat;
    hud_rule_op_t rule_op;
    float rule_threshold;
};

struct pending_rule_t {
    hud_rule_stat_t stat;
    hud_rule_op_t op;
    float threshold;
    float rgba[4];
};

struct legacy_state_t {
    const hud_host_t *host;
    hud_profile_t *prof;
    hud_legacy_import_report_t *report;

    float cur_x;
    float cur_y;
    float cur_w;
    float cur_h;
    int align_h; // 1=LEFT, 2=CENTER, 3=RIGHT
    int align_v; // 1=TOP, 2=MIDDLE, 3=BOTTOM
    int scale_mode; // 0=DEFAULTSCALE, 1=NOSCALE, 2=SCALEBYWIDTH, 3=SCALEBYHEIGHT
    float color[4];
    bool use_team_color;
    char font_family[64];
    float font_size_hu;
    std::uint8_t font_style;
    char weapon_select_icon[128];

    legacy_cond_t cond_stack[kMaxCondDepth];
    int cond_depth;
    int cond_overflow;

    std::vector<pending_rule_t> pending_rules;
    std::vector<std::string> include_stack;
    std::string current_include_hint;

    int primary_idx[HUD_W_COUNT];
    int next_z;
};

void InitLegacyState(legacy_state_t *st, const hud_host_t *host, hud_profile_t *prof, hud_legacy_import_report_t *rep)
{
    st->host = host;
    st->prof = prof;
    st->report = rep;
    st->cur_x = 0.0f;
    st->cur_y = 0.0f;
    st->cur_w = 0.0f;
    st->cur_h = 0.0f;
    st->align_h = 1;
    st->align_v = 1;
    st->scale_mode = 0;
    st->color[0] = 1.0f; st->color[1] = 1.0f; st->color[2] = 1.0f; st->color[3] = 1.0f;
    st->use_team_color = false;
    CopyStrSafe(st->font_family, sizeof(st->font_family), "con_fontSystem");
    st->font_size_hu = 8.0f;
    st->font_style = HUD_FONT_NORMAL;
    st->weapon_select_icon[0] = '\0';
    st->cond_depth = 0;
    st->cond_overflow = 0;
    st->next_z = 5;
    for (int i = 0; i < HUD_W_COUNT; ++i) st->primary_idx[i] = -1;
}

void ComputeActiveVis(const legacy_state_t *st,
                      std::uint32_t *out_viewer, std::uint32_t *out_gt,
                      std::uint32_t *out_state, std::uint32_t *out_forbid)
{
    std::uint32_t vv = 0, vg = 0, vs = 0, vf = 0;
    for (int i = 0; i < st->cond_depth; ++i) {
        vv |= st->cond_stack[i].vis_viewer_any;
        vg |= st->cond_stack[i].vis_gametype_any;
        vs |= st->cond_stack[i].vis_state_all;
        vf |= st->cond_stack[i].vis_forbid;
    }
    *out_viewer = vv;
    *out_gt     = vg;
    *out_state  = vs;
    *out_forbid = vf;
}

void MakeUniqueId(const hud_profile_t *prof, const char *base, char *out, std::size_t cap)
{
    CopyStrSafe(out, cap, base);
    auto exists = [&](const char *cand) -> bool {
        for (int i = 0; i < prof->num_widgets; ++i) {
            if (StrIEq(prof->widgets[i].id, cand)) return true;
        }
        return false;
    };
    if (!exists(out)) return;
    for (int n = 2; n < 999; ++n) {
        char cand[48];
        std::snprintf(cand, sizeof(cand), "%s_%d", base, n);
        if (!exists(cand)) {
            CopyStrSafe(out, cap, cand);
            return;
        }
    }
}

void AssignGeometryFromLegacy(const legacy_state_t *st, hud_widget_t *w,
                              float cx_800, float cy_600, float cw_800, float ch_600,
                              bool force_fullscreen)
{
    if (force_fullscreen || (cw_800 >= 760.0f && ch_600 >= 560.0f)) {
        w->use_safe_area = false;
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->anchor_v = HUD_ANCHOR_TOP;
        w->pivot_h  = HUD_ANCHOR_LEFT;
        w->pivot_v  = HUD_ANCHOR_TOP;
        w->x = HudDimPx(0.0f);
        w->y = HudDimPx(0.0f);
        w->w = HudDimPct(100.0f);
        w->h = HudDimPct(100.0f);
        return;
    }

    const float x_scale = (st->scale_mode == 3) ? 0.6f : 0.8f; // 1920/800/3 = 0.8; 1080/600/3 = 0.6
    const float y_scale = 0.6f;
    const float hu_x = cx_800 * x_scale;
    const float hu_y = cy_600 * y_scale;
    const float hu_w = (cw_800 > 0.0f) ? (cw_800 * x_scale) : 48.0f;
    const float hu_h = (ch_600 > 0.0f) ? (ch_600 * y_scale) : 16.0f;

    w->use_safe_area = true;
    w->pivot_h = (st->align_h == 2) ? HUD_ANCHOR_CENTER : ((st->align_h == 3) ? HUD_ANCHOR_RIGHT : HUD_ANCHOR_LEFT);
    w->pivot_v = (st->align_v == 2) ? HUD_ANCHOR_MIDDLE : ((st->align_v == 3) ? HUD_ANCHOR_BOTTOM : HUD_ANCHOR_TOP);

    if (hu_x < 213.3f) {
        w->anchor_h = HUD_ANCHOR_LEFT;
        w->x = HudDimHu(hu_x);
    } else if (hu_x > 426.7f) {
        w->anchor_h = HUD_ANCHOR_RIGHT;
        w->x = HudDimHu(hu_x - 640.0f);
    } else {
        w->anchor_h = HUD_ANCHOR_CENTER;
        w->x = HudDimHu(hu_x - 320.0f);
    }

    if (hu_y < 120.0f) {
        w->anchor_v = HUD_ANCHOR_TOP;
        w->y = HudDimHu(hu_y);
    } else if (hu_y > 240.0f) {
        w->anchor_v = HUD_ANCHOR_BOTTOM;
        w->y = HudDimHu(hu_y - 360.0f);
    } else {
        w->anchor_v = HUD_ANCHOR_MIDDLE;
        w->y = HudDimHu(hu_y - 180.0f);
    }

    w->w = HudDimHu(ClampF(hu_w, 4.0f, 640.0f));
    w->h = HudDimHu(ClampF(hu_h, 4.0f, 360.0f));
}

void AttachPendingRules(legacy_state_t *st, hud_widget_t *w, hud_rule_stat_t stat)
{
    for (std::size_t i = 0; i < st->pending_rules.size(); ++i) {
        const pending_rule_t &pr = st->pending_rules[i];
        if (pr.stat != stat) continue;
        if (w->style.num_rules >= HUD_MAX_RULES) break;
        bool dup = false;
        for (std::uint8_t r = 0; r < w->style.num_rules; ++r) {
            if (w->style.rules[r].stat_id == pr.stat &&
                w->style.rules[r].op == pr.op &&
                std::fabs(w->style.rules[r].threshold - pr.threshold) < 1e-3f) {
                for (int c = 0; c < 4; ++c) w->style.rules[r].fg_color[c] = pr.rgba[c];
                dup = true;
                break;
            }
        }
        if (!dup) {
            hud_color_rule_t &nr = w->style.rules[w->style.num_rules++];
            std::memset(&nr, 0, sizeof(nr));
            nr.stat_id = pr.stat;
            nr.op = pr.op;
            nr.threshold = pr.threshold;
            nr.override_fg = true;
            for (int c = 0; c < 4; ++c) nr.fg_color[c] = pr.rgba[c];
            if (pr.stat == HUD_STAT_HEALTH && pr.op == RULE_LT && pr.threshold <= 26.0f) {
                nr.pulse = true;
            }
        }
    }
}

hud_widget_t *AddOrGetWidget(legacy_state_t *st, hud_widget_type_t type, bool coalesce, bool *out_created)
{
    if (out_created) *out_created = false;
    if (coalesce && st->primary_idx[type] >= 0 && st->primary_idx[type] < st->prof->num_widgets) {
        return &st->prof->widgets[st->primary_idx[type]];
    }
    if (st->prof->num_widgets >= HUD_MAX_WIDGETS) {
        return nullptr;
    }
    const int idx = st->prof->num_widgets++;
    hud_widget_t *w = &st->prof->widgets[idx];
    HudWidgetInitDefault(w, type);
    MakeUniqueId(st->prof, HudWidgetTypeToName(type), w->id, sizeof(w->id));
    w->z_order = (std::int16_t)st->next_z++;
    CopyStrSafe(w->style.font_family, sizeof(w->style.font_family), st->font_family);
    w->style.font_size = ClampF(st->font_size_hu, 4.0f, 48.0f);
    w->style.font_style = st->font_style;
    w->style.text_shadow = true;
    w->style.shadow_offset = HudDimHu(0.6f);
    w->style.text_align = (st->align_h == 2) ? 1 : ((st->align_h == 3) ? 2 : 0);
    w->style.use_team_color = st->use_team_color;
    for (int c = 0; c < 4; ++c) w->style.fg_color[c] = st->color[c];
    ComputeActiveVis(st, &w->vis_viewer_any, &w->vis_gametype_any, &w->vis_state_all, &w->vis_forbid);
    if (coalesce) {
        st->primary_idx[type] = idx;
    }
    if (out_created) *out_created = true;
    if (st->report) ++st->report->widgets_created;
    return w;
}

void ParseIfCondition(const std::vector<std::string> &args_raw, bool invert, legacy_cond_t *out)
{
    std::memset(out, 0, sizeof(*out));
    if (args_raw.empty()) return;

    // Normalize: e.g. `%HEALTH < 25`, `%RACE == 0`, `%SCOREBOARD`, `%AMMO < %LOW_AMMO`
    std::string var;
    std::string op_str;
    std::string rhs_str;

    if (!args_raw[0].empty() && args_raw[0][0] == '%') {
        for (std::size_t i = 1; i < args_raw[0].size(); ++i) {
            var.push_back((char)std::toupper((unsigned char)args_raw[0][i]));
        }
    }
    if (args_raw.size() >= 3) {
        op_str = args_raw[1];
        rhs_str = args_raw[2];
    }

    float rhs_val = 0.0f;
    bool rhs_is_low_ammo = false;
    if (!rhs_str.empty()) {
        if (rhs_str[0] == '#') {
            LookupLegacyConstant(rhs_str.c_str() + 1, &rhs_val);
        } else if (rhs_str[0] == '%') {
            if (StrIEq(rhs_str.c_str() + 1, "LOW_AMMO")) {
                rhs_is_low_ammo = true;
            } else {
                LookupLegacyVarStatic(rhs_str.c_str() + 1, &rhs_val);
            }
        } else {
            rhs_val = (float)std::strtod(rhs_str.c_str(), nullptr);
            if (!std::isfinite(rhs_val)) rhs_val = 0.0f;
        }
    }

    const bool is_truthy_check = (op_str.empty() && !invert) ||
                                 (op_str == "==" && rhs_val != 0.0f && !invert) ||
                                 (op_str == "!=" && rhs_val == 0.0f && !invert) ||
                                 (op_str == "==" && rhs_val == 0.0f && invert);
    const bool is_falsy_check  = (op_str.empty() && invert) ||
                                 (op_str == "==" && rhs_val == 0.0f && !invert) ||
                                 (op_str == "!=" && rhs_val != 0.0f && !invert) ||
                                 (op_str == "==" && rhs_val != 0.0f && invert);

    if (var == "RACE") {
        if (is_falsy_check) out->vis_forbid |= HUD_VIS_RACE_MODE;
        else if (is_truthy_check) out->vis_gametype_any |= HUD_VIS_RACE_MODE;
        return;
    }
    if (var == "TUTORIAL") {
        if (is_falsy_check) out->vis_forbid |= HUD_VIS_TUTORIAL;
        else if (is_truthy_check) out->vis_gametype_any |= HUD_VIS_TUTORIAL;
        return;
    }
    if (var == "INSTAGIB") {
        if (is_falsy_check) out->vis_forbid |= HUD_VIS_INSTAGIB;
        else if (is_truthy_check) out->vis_gametype_any |= HUD_VIS_INSTAGIB;
        return;
    }
    if (var == "TEAMBASED") {
        if (is_truthy_check) out->vis_gametype_any |= HUD_VIS_TEAM_MODE;
        else if (is_falsy_check) out->vis_gametype_any |= HUD_VIS_FFA_MODE;
        return;
    }
    if (var == "SCOREBOARD") {
        if (is_truthy_check) out->vis_state_all |= HUD_VIS_SCOREBOARD;
        else if (is_falsy_check) out->vis_forbid |= HUD_VIS_SCOREBOARD;
        return;
    }
    if (var == "DEMOPLAYING") {
        if (is_truthy_check) out->vis_state_all |= HUD_VIS_DEMO;
        else if (is_falsy_check) out->vis_forbid |= HUD_VIS_DEMO;
        return;
    }
    if (var == "CHASING") {
        if (is_truthy_check) out->vis_viewer_any |= HUD_VIS_CHASING;
        return;
    }
    if (var == "TEAM" && op_str == "!=" && rhs_val == 0.0f) {
        out->vis_viewer_any |= HUD_VIS_PLAYING | HUD_VIS_CHASING;
        return;
    }
    if (var == "MATCH_STATE") {
        if ((op_str == "<" || op_str == "!=") && rhs_val == 4.0f) {
            out->vis_forbid |= HUD_VIS_POSTMATCH;
        } else if (op_str == "==" && rhs_val == 1.0f) {
            out->vis_state_all |= HUD_VIS_WARMUP;
        }
        return;
    }
    if (var == "HEALTH" && op_str == "!=" && rhs_val <= -9000.0f) {
        out->vis_viewer_any |= HUD_VIS_PLAYING | HUD_VIS_CHASING;
        return;
    }

    // Stat threshold rule capture (for setColor inside the block)
    hud_rule_stat_t rstat = HUD_STAT_NONE;
    if (var == "HEALTH") rstat = HUD_STAT_HEALTH;
    else if (var == "ARMOR") rstat = HUD_STAT_ARMOR;
    else if (var == "AMMO") rstat = rhs_is_low_ammo ? HUD_STAT_AMMO_LOW : HUD_STAT_AMMO;
    else if (var == "SCORE") rstat = HUD_STAT_SCORE;
    else if (var == "PICKUP_ITEM") rstat = HUD_STAT_PICKUP_ITEM;

    if (rstat != HUD_STAT_NONE && !op_str.empty()) {
        out->is_stat_rule = true;
        out->rule_stat = rstat;
        if (rhs_is_low_ammo) {
            out->rule_op = RULE_EQ;
            out->rule_threshold = 1.0f;
        } else {
            if (op_str == "<")       out->rule_op = RULE_LT;
            else if (op_str == "<=") out->rule_op = RULE_LE;
            else if (op_str == ">")  out->rule_op = RULE_GT;
            else if (op_str == ">=") out->rule_op = RULE_GE;
            else if (op_str == "==") out->rule_op = RULE_EQ;
            else                     out->rule_op = RULE_NE;
            out->rule_threshold = rhs_val;
        }
    }
}

bool LoadHostFileText(const hud_host_t *host, const char *path, std::string *out_text)
{
    if (!host || !host->FS_FOpenFile || !host->FS_Read || !host->FS_FCloseFile || !path || !path[0]) {
        return false;
    }
    int filenum = 0;
    const int len = host->FS_FOpenFile(path, &filenum, HUD_ED_FS_READ);
    if (len <= 0 || filenum == 0 || len > 512 * 1024) {
        if (filenum != 0) host->FS_FCloseFile(filenum);
        return false;
    }
    std::string buf((std::size_t)len, '\0');
    const int n = host->FS_Read(&buf[0], (std::size_t)len, filenum);
    host->FS_FCloseFile(filenum);
    if (n <= 0) return false;
    buf.resize((std::size_t)n);
    *out_text = buf;
    return true;
}

void ExecuteLegacyScript(legacy_state_t *st, const char *src, std::size_t len, int depth);

void ProcessLegacyCommand(legacy_state_t *st, const std::string &cmd_line, int depth)
{
    std::vector<std::string> toks;
    TokenizeCommand(cmd_line, &toks);
    if (toks.empty()) return;

    const std::string &cmd = toks[0];
    std::vector<std::string> raw_args(toks.begin() + 1, toks.end());
    std::vector<std::vector<std::string> > args;
    SplitLegacyArgs(raw_args, &args);

    if (st->report) ++st->report->commands_parsed;

    // 1. Preprocessor / Control flow
    if (StrIEq(cmd.c_str(), "include")) {
        if (raw_args.empty() || depth >= kMaxIncludeDepth) return;
        std::string rel;
        if (!SanitizeLegacyRelPath(raw_args[0].c_str(), &rel)) {
            return;
        }
        std::string inc_text;
        char cand[4][160];
        const int lens[4] = {
            std::snprintf(cand[0], sizeof(cand[0]), "huds/inc/%s.hud", rel.c_str()),
            std::snprintf(cand[1], sizeof(cand[1]), "huds/inc/%s", rel.c_str()),
            std::snprintf(cand[2], sizeof(cand[2]), "huds/%s.hud", rel.c_str()),
            std::snprintf(cand[3], sizeof(cand[3]), "huds/%s", rel.c_str())
        };
        bool loaded = false;
        std::string resolved_canon;
        for (int c = 0; c < 4; ++c) {
            if (lens[c] <= 0 || (std::size_t)lens[c] >= sizeof(cand[c])) {
                continue;
            }
            const std::string canon = ToLowerStr(cand[c]);
            for (std::size_t i = 0; i < st->include_stack.size(); ++i) {
                if (st->include_stack[i] == canon) {
                    return;
                }
            }
            if (LoadHostFileText(st->host, cand[c], &inc_text)) {
                loaded = true;
                resolved_canon = canon;
                break;
            }
        }
        if (loaded) {
            if (st->report) ++st->report->includes_expanded;
            const std::string prev_hint = st->current_include_hint;
            st->current_include_hint = rel;
            st->include_stack.push_back(resolved_canon);
            ExecuteLegacyScript(st, inc_text.c_str(), inc_text.size(), depth + 1);
            st->include_stack.pop_back();
            st->current_include_hint = prev_hint;
        } else {
            // Even if include file isn't found in a mock VFS, recognize canonical standard includes
            if (StrContainsI(rel.c_str(), "strafe")) {
                bool cr = false;
                if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_STRAFE, true, &cr)) {
                    if (cr) { AssignGeometryFromLegacy(st, w, 0, 0, 800, 600, true); w->param_int[0] = 1; }
                }
            } else if (StrContainsI(rel.c_str(), "zoom")) {
                bool cr = false;
                if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_ZOOM, true, &cr)) {
                    if (cr) { AssignGeometryFromLegacy(st, w, 0, 0, 800, 600, true); w->z_order = -25; }
                }
            } else if (StrContainsI(rel.c_str(), "damage_indicator")) {
                bool cr = false;
                if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_DAMAGE_INDICATOR, true, &cr)) {
                    if (cr) { AssignGeometryFromLegacy(st, w, 0, 0, 800, 600, true); w->z_order = -10; }
                }
            }
        }
        return;
    }

    if (StrIEq(cmd.c_str(), "if") || StrIEq(cmd.c_str(), "ifnot")) {
        if (st->cond_depth < kMaxCondDepth) {
            ParseIfCondition(raw_args, StrIEq(cmd.c_str(), "ifnot"), &st->cond_stack[st->cond_depth]);
            ++st->cond_depth;
        } else {
            ++st->cond_overflow;
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "endif")) {
        if (st->cond_overflow > 0) {
            --st->cond_overflow;
        } else if (st->cond_depth > 0) {
            --st->cond_depth;
        }
        return;
    }

    // 2. State setters
    if (StrIEq(cmd.c_str(), "setCursor") && args.size() >= 2) {
        st->cur_x = ClampF(EvalExprTokens(args[0]).num, -100000.0f, 100000.0f);
        st->cur_y = ClampF(EvalExprTokens(args[1]).num, -100000.0f, 100000.0f);
        return;
    }
    if (StrIEq(cmd.c_str(), "moveCursor") && args.size() >= 2) {
        st->cur_x = ClampF(st->cur_x + EvalExprTokens(args[0]).num, -100000.0f, 100000.0f);
        st->cur_y = ClampF(st->cur_y + EvalExprTokens(args[1]).num, -100000.0f, 100000.0f);
        return;
    }
    if (StrIEq(cmd.c_str(), "setSize") && args.size() >= 2) {
        st->cur_w = ClampF(EvalExprTokens(args[0]).num, -100000.0f, 100000.0f);
        st->cur_h = ClampF(EvalExprTokens(args[1]).num, -100000.0f, 100000.0f);
        return;
    }
    if (StrIEq(cmd.c_str(), "setWidth") && args.size() >= 1) {
        st->cur_w = ClampF(EvalExprTokens(args[0]).num, -100000.0f, 100000.0f);
        return;
    }
    if (StrIEq(cmd.c_str(), "setHeight") && args.size() >= 1) {
        st->cur_h = ClampF(EvalExprTokens(args[0]).num, -100000.0f, 100000.0f);
        return;
    }
    if (StrIEq(cmd.c_str(), "setAlign") && args.size() >= 2) {
        const int ah = SafeFloatToInt(EvalExprTokens(args[0]).num, -1000000, 1000000);
        const int av = SafeFloatToInt(EvalExprTokens(args[1]).num, -1000000, 1000000);
        st->align_h = (ah >= 1 && ah <= 3) ? ah : 1;
        st->align_v = (av >= 1 && av <= 3) ? av : 1;
        return;
    }
    if (StrIEq(cmd.c_str(), "setScale") && args.size() >= 1) {
        st->scale_mode = SafeFloatToInt(EvalExprTokens(args[0]).num, -1000000, 1000000);
        return;
    }
    if (StrIEq(cmd.c_str(), "setColor") && args.size() >= 4) {
        st->color[0] = ClampF(EvalExprTokens(args[0]).num, 0.0f, 1.0f);
        st->color[1] = ClampF(EvalExprTokens(args[1]).num, 0.0f, 1.0f);
        st->color[2] = ClampF(EvalExprTokens(args[2]).num, 0.0f, 1.0f);
        st->color[3] = ClampF(EvalExprTokens(args[3]).num, 0.0f, 1.0f);
        st->use_team_color = false;
        // If inside a stat-threshold `if`, capture as a pending color rule
        for (int i = st->cond_depth - 1; i >= 0; --i) {
            if (st->cond_stack[i].is_stat_rule) {
                pending_rule_t pr;
                pr.stat = st->cond_stack[i].rule_stat;
                pr.op = st->cond_stack[i].rule_op;
                pr.threshold = st->cond_stack[i].rule_threshold;
                for (int c = 0; c < 4; ++c) pr.rgba[c] = st->color[c];
                st->pending_rules.push_back(pr);
                break;
            }
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "setColorAlpha") && args.size() >= 1) {
        st->color[3] = ClampF(EvalExprTokens(args[0]).num, 0.0f, 1.0f);
        return;
    }
    if (StrIEq(cmd.c_str(), "setColorToTeamColor")) {
        st->use_team_color = true;
        return;
    }
    if ((StrIEq(cmd.c_str(), "setFontFamily") || StrIEq(cmd.c_str(), "setSpecialFontFamily")) && !raw_args.empty()) {
        CopyStrSafe(st->font_family, sizeof(st->font_family), raw_args[0].c_str());
        return;
    }
    if (StrIEq(cmd.c_str(), "setFontSize") && !raw_args.empty()) {
        if (StrIEq(raw_args[0].c_str(), "con_fontSystemSmall"))       st->font_size_hu = 7.5f;
        else if (StrIEq(raw_args[0].c_str(), "con_fontSystemMedium")) st->font_size_hu = 10.5f;
        else if (StrIEq(raw_args[0].c_str(), "con_fontSystemBig"))    st->font_size_hu = 14.5f;
        else {
            const float px = EvalExprTokens(args[0]).num;
            if (px > 1.0f) st->font_size_hu = ClampF(px * 0.6f, 4.0f, 48.0f);
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "setFontStyle") && !raw_args.empty()) {
        if (StrIEq(raw_args[0].c_str(), "bold"))             st->font_style = HUD_FONT_BOLD;
        else if (StrIEq(raw_args[0].c_str(), "italic"))      st->font_style = HUD_FONT_ITALIC;
        else if (StrIEq(raw_args[0].c_str(), "bold-italic")) st->font_style = HUD_FONT_BOLD_ITALIC;
        else                                                 st->font_style = HUD_FONT_NORMAL;
        return;
    }
    if (StrIEq(cmd.c_str(), "setCustomWeaponSelect") && !raw_args.empty()) {
        CopyStrSafe(st->weapon_select_icon, sizeof(st->weapon_select_icon), raw_args[0].c_str());
        return;
    }
    if (StrIEq(cmd.c_str(), "setCustomWeaponIcons") || StrIEq(cmd.c_str(), "resetCustomWeaponIcons") ||
        StrIEq(cmd.c_str(), "setRotationSpeed")) {
        return;
    }

    // 3. Draw commands -> Native widgets
    if (StrIEq(cmd.c_str(), "drawCrossHair")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_CROSSHAIR, true, &cr)) {
            if (cr) {
                w->use_safe_area = false;
                w->z_order = 50;
                w->anchor_h = HUD_ANCHOR_CENTER; w->anchor_v = HUD_ANCHOR_MIDDLE;
                w->pivot_h  = HUD_ANCHOR_CENTER; w->pivot_v  = HUD_ANCHOR_MIDDLE;
                w->x = HudDimHu(0.0f); w->y = HudDimHu(0.0f);
                w->w = HudDimHu(48.0f); w->h = HudDimHu(48.0f);
            }
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawClock")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_CLOCK, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                     st->cur_w > 0 ? st->cur_w : 120.0f,
                                     st->cur_h > 0 ? st->cur_h : 36.0f, false);
            w->style.show_value = true;
            w->style.show_label = true;
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawObituaries")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_OBITUARIES, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                     st->cur_w > 0 ? st->cur_w : 220.0f,
                                     st->cur_h > 0 ? st->cur_h : 120.0f, false);
            w->style.show_icon = true;
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawVoices")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_VOICES, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                     st->cur_w > 0 ? st->cur_w : 180.0f,
                                     st->cur_h > 0 ? st->cur_h : 100.0f, false);
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawAwards")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_AWARDS, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                     st->cur_w > 0 ? st->cur_w : 280.0f,
                                     st->cur_h > 0 ? st->cur_h : 60.0f, false);
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawChat")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_CHAT, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                     st->cur_w > 0 ? st->cur_w : 380.0f,
                                     st->cur_h > 0 ? st->cur_h : 120.0f, false);
            if (args.size() >= 3 && !args[2].empty()) {
                CopyStrSafe(w->param_str, sizeof(w->param_str), args[2][0].c_str());
            }
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawMiniMap")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_MINIMAP, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                     st->cur_w > 0 ? st->cur_w : 160.0f,
                                     st->cur_h > 0 ? st->cur_h : 160.0f, false);
            w->param_int[0] = 1;
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawKeyState")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_KEYSTATE, true, &cr)) {
            if (cr) {
                AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 72.0f, 120.0f, false);
                w->style.show_icon = true;
            }
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawNet")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_NET_ICON, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                     st->cur_w > 0 ? st->cur_w : 36.0f,
                                     st->cur_h > 0 ? st->cur_h : 36.0f, false);
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawPointing")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_POINTED_PLAYER, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 150.0f, 32.0f, false);
            w->style.show_bar = true;
            w->style.bar_mode = HUD_BAR_HORIZONTAL;
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawTeamInfo")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_TEAM_INFO, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 200.0f, 120.0f, false);
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawTeamMates")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_TEAMMATES, true, &cr)) {
            if (cr) { AssignGeometryFromLegacy(st, w, 0, 0, 800, 600, true); w->z_order = -8; }
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawDamageNumbers")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_DAMAGE_NUMBERS, true, &cr)) {
            if (cr) { AssignGeometryFromLegacy(st, w, 0, 0, 800, 600, true); w->z_order = -9; }
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawHelpString")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_HELP_MESSAGE, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 380.0f, 80.0f, false);
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawWeaponCross")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_WEAPON_CROSS, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 200.0f, 200.0f, false);
            w->style.numeric_sprites = true;
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawWeaponIcons") || StrIEq(cmd.c_str(), "drawWeaponStrongAmmo") ||
        StrIEq(cmd.c_str(), "drawWeaponWeakAmmo")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_WEAPON_BAR, true, &cr)) {
            if (cr || StrIEq(cmd.c_str(), "drawWeaponIcons")) {
                const float iw = (args.size() >= 3) ? EvalExprTokens(args[2]).num : 36.0f;
                const float ih = (args.size() >= 4) ? EvalExprTokens(args[3]).num : 36.0f;
                const float ox = (args.size() >= 1) ? EvalExprTokens(args[0]).num : 36.0f;
                const float oy = (args.size() >= 2) ? EvalExprTokens(args[1]).num : 0.0f;
                const bool vert = std::fabs(oy) > std::fabs(ox);
                w->style.layout_dir = vert ? 1 : 0;
                w->style.icon_size = ClampF((ih > 0 ? ih : 36.0f) * 0.6f, 8.0f, 64.0f);
                const float span_w = vert ? (iw > 0 ? iw : 48.0f) : ((std::fabs(ox) > 4.0f ? std::fabs(ox) : 36.0f) * 9.0f);
                const float span_h = vert ? ((std::fabs(oy) > 4.0f ? std::fabs(oy) : 36.0f) * 9.0f) : (ih > 0 ? ih : 48.0f);
                AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, span_w, span_h, false);
                w->style.show_icon = true;
                w->style.show_value = true;
                w->style.numeric_sprites = true;
                if (st->weapon_select_icon[0] != '\0') {
                    CopyStrSafe(w->param_str, sizeof(w->param_str), st->weapon_select_icon);
                }
            }
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawWeaponIcon")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_AMMO, true, &cr)) {
            if (cr) {
                AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                         st->cur_w > 0 ? st->cur_w : 48.0f,
                                         st->cur_h > 0 ? st->cur_h : 48.0f, false);
                w->style.show_icon = true;
                w->style.show_bar = false;
                w->style.bar_mode = HUD_BAR_NONE;
                w->param_int[0] = 1; // overlay icon + ammo
            }
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawItemNameFromIndex")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_PICKUP, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 180.0f, 24.0f, false);
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawPlayerName") || StrIEq(cmd.c_str(), "drawCleanPlayerName")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_CHASING, true, &cr)) {
            AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 180.0f, 24.0f, false);
        }
        return;
    }
    if (StrIEq(cmd.c_str(), "drawTimer")) {
        bool cr = false;
        if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_RACE_TIMERS, true, &cr)) {
            if (cr) AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 260.0f, 44.0f, false);
        }
        return;
    }

    // Numeric / bar commands driven by %STAT
    if (StrIEq(cmd.c_str(), "drawNum") || StrIEq(cmd.c_str(), "drawNum2") || StrIEq(cmd.c_str(), "drawStretchNum") ||
        StrIEq(cmd.c_str(), "drawBar") || StrIEq(cmd.c_str(), "drawPicBar")) {
        const bool is_bar = StrIEq(cmd.c_str(), "drawBar") || StrIEq(cmd.c_str(), "drawPicBar");
        const bool is_picbar = StrIEq(cmd.c_str(), "drawPicBar");
        const bool is_sprite_num = StrIEq(cmd.c_str(), "drawNum") || StrIEq(cmd.c_str(), "drawStretchNum");
        const expr_val_t v0 = !args.empty() ? EvalExprTokens(args[0]) : expr_val_t();
        const std::string &sym = v0.var_sym;

        if (sym == "HEALTH" || sym == "ARMOR") {
            const hud_widget_type_t wt = (sym == "HEALTH") ? HUD_W_HEALTH : HUD_W_ARMOR;
            const hud_rule_stat_t rstat = (sym == "HEALTH") ? HUD_STAT_HEALTH : HUD_STAT_ARMOR;
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, wt, true, &cr)) {
                if (cr || is_bar) {
                    AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                             st->cur_w > 0 ? st->cur_w : 140.0f,
                                             st->cur_h > 0 ? st->cur_h : 28.0f, false);
                }
                if (is_bar) {
                    w->style.show_bar = true;
                    w->style.bar_mode = HUD_BAR_HORIZONTAL;
                    if (args.size() >= 2) {
                        const float mv = EvalExprTokens(args[1]).num;
                        if (std::isfinite(mv) && mv > 0.0f && mv <= 1000000.0f) w->param_float[0] = mv;
                    }
                    if (is_picbar && args.size() >= 3 && !args[2].empty()) {
                        CopyStrSafe(w->param_str, sizeof(w->param_str), args[2][0].c_str());
                    }
                } else {
                    w->style.show_value = true;
                    w->style.numeric_sprites = is_sprite_num;
                    if (is_sprite_num && st->cur_h > 1.0f) {
                        w->param_float[1] = ClampF(st->cur_h * 0.6f, 6.0f, 48.0f);
                    }
                }
                AttachPendingRules(st, w, rstat);
            }
            return;
        }
        if (sym == "AMMO" || sym == "WEAK_AMMO") {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_AMMO, true, &cr)) {
                if (cr) {
                    AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                             st->cur_w > 0 ? st->cur_w : 56.0f,
                                             st->cur_h > 0 ? st->cur_h : 32.0f, false);
                }
                w->style.show_value = true;
                w->style.numeric_sprites = is_sprite_num;
                AttachPendingRules(st, w, HUD_STAT_AMMO_LOW);
                AttachPendingRules(st, w, HUD_STAT_AMMO);
            }
            return;
        }
        if (sym == "SPEED") {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_SPEED, true, &cr)) {
                AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                         st->cur_w > 0 ? st->cur_w : 64.0f,
                                         st->cur_h > 0 ? st->cur_h : 18.0f, false);
                w->style.show_value = true;
                w->style.numeric_sprites = is_sprite_num;
            }
            return;
        }
        if (sym == "FPS") {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_FPS, true, &cr)) {
                AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y,
                                         st->cur_w > 0 ? st->cur_w : 64.0f,
                                         st->cur_h > 0 ? st->cur_h : 18.0f, false);
                w->style.show_value = true;
                w->style.numeric_sprites = is_sprite_num;
            }
            return;
        }
        if (sym == "TEAM_ALPHA_SCORE" || sym == "TEAM_BETA_SCORE") {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_SCORES_TEAM, true, &cr)) {
                if (cr) {
                    AssignGeometryFromLegacy(st, w, 400.0f, st->cur_y, 220.0f, 24.0f, false);
                    w->style.numeric_sprites = is_sprite_num;
                    w->style.use_team_color = true;
                }
            }
            return;
        }
        if (sym == "SCORE") {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_SCORES_INDIVIDUAL, true, &cr)) {
                AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 96.0f, 24.0f, false);
                w->style.numeric_sprites = is_sprite_num;
                AttachPendingRules(st, w, HUD_STAT_SCORE);
            }
            return;
        }
        if (StrContainsI(sym.c_str(), "POWERUP_")) {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_POWERUPS, true, &cr)) {
                if (cr) AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 120.0f, 40.0f, false);
            }
            return;
        }
        if (StrContainsI(sym.c_str(), "PROGRESS_")) {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_TEAM_STATUS, true, &cr)) {
                if (cr) AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 240.0f, 40.0f, false);
            }
            return;
        }
        if (StrContainsI(st->current_include_hint.c_str(), "strafe")) {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_STRAFE, true, &cr)) {
                if (cr) { AssignGeometryFromLegacy(st, w, 0, 0, 800, 600, true); w->param_int[0] = 1; }
            }
            return;
        }
        if (st->report) ++st->report->commands_skipped;
        return;
    }

    if (StrIEq(cmd.c_str(), "drawPicByName") || StrIEq(cmd.c_str(), "drawSubPicByName") ||
        StrIEq(cmd.c_str(), "drawRotatedPicByName")) {
        const std::string tex = !raw_args.empty() ? raw_args[0] : "";
        if (StrContainsI(tex.c_str(), "progressbar")) {
            // Track image already handled by health/armor bar_texture
            return;
        }
        if (StrContainsI(tex.c_str(), "zoom")) {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_ZOOM, true, &cr)) {
                if (cr) {
                    AssignGeometryFromLegacy(st, w, 0, 0, 800, 600, true);
                    w->z_order = -25;
                }
            }
            return;
        }
        if (StrContainsI(tex.c_str(), "damage") || StrContainsI(st->current_include_hint.c_str(), "damage_indicator")) {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_DAMAGE_INDICATOR, true, &cr)) {
                if (cr) {
                    AssignGeometryFromLegacy(st, w, 0, 0, 800, 600, true);
                    w->z_order = -10;
                }
            }
            return;
        }
        if (StrIEq(tex.c_str(), "*whiteImage") || StrIEq(tex.c_str(), "$whiteimage") || StrIEq(tex.c_str(), "*white")) {
            // Skip tiny health/armor backdrop rects inside health/armor includes
            if (StrContainsI(st->current_include_hint.c_str(), "health") ||
                StrContainsI(st->current_include_hint.c_str(), "armor")) {
                return;
            }
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_CUSTOM_BOX, false, &cr)) {
                const bool is_sb = (w->vis_state_all & HUD_VIS_SCOREBOARD) != 0;
                AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, st->cur_w, st->cur_h, is_sb);
                for (int c = 0; c < 4; ++c) w->style.bg_color[c] = st->color[c];
                if (is_sb) {
                    CopyStrSafe(w->id, sizeof(w->id), "scoreboard_dim");
                    w->z_order = -20;
                }
            }
            return;
        }
        if (!tex.empty()) {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_CUSTOM_ICON, false, &cr)) {
                AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, st->cur_w, st->cur_h, false);
                CopyStrSafe(w->param_str, sizeof(w->param_str), tex.c_str());
            }
        }
        return;
    }

    if (StrIEq(cmd.c_str(), "drawString")) {
        const std::string text = JoinTokens(raw_args);
        if (StrContainsI(text.c_str(), "STUN")) {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_STUNNED, true, &cr)) {
                AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 96.0f, 20.0f, false);
            }
            return;
        }
        if (StrContainsI(text.c_str(), "AMMO")) {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_AMMO_WARNING, true, &cr)) {
                AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 160.0f, 28.0f, false);
            }
            return;
        }
        if (!text.empty()) {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_CUSTOM_TEXT, false, &cr)) {
                AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 120.0f, 20.0f, false);
                CopyStrSafe(w->param_str, sizeof(w->param_str), text.c_str());
            }
        }
        return;
    }

    if (StrIEq(cmd.c_str(), "drawPicByItemIndex") || StrIEq(cmd.c_str(), "drawPicByIndex") ||
        StrIEq(cmd.c_str(), "drawConfigString") || StrIEq(cmd.c_str(), "drawCleanConfigString")) {
        if (StrContainsI(st->current_include_hint.c_str(), "item_timers")) {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_ITEM_TIMERS, true, &cr)) {
                if (cr) AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 64.0f, 180.0f, false);
            }
            return;
        }
        if (StrContainsI(st->current_include_hint.c_str(), "download")) {
            bool cr = false;
            if (hud_widget_t *w = AddOrGetWidget(st, HUD_W_DOWNLOAD, true, &cr)) {
                if (cr) AssignGeometryFromLegacy(st, w, st->cur_x, st->cur_y, 160.0f, 28.0f, false);
            }
            return;
        }
        return;
    }

    if (st->report) ++st->report->commands_skipped;
}

void ExecuteLegacyScript(legacy_state_t *st, const char *src, std::size_t len, int depth)
{
    if (!src || len == 0 || depth > kMaxIncludeDepth) return;

    // Strip /* ... */ and // ... comments while splitting into logical commands by '\n' or ';'
    std::string cur;
    bool in_block_comment = false;
    bool in_line_comment = false;
    bool in_quotes = false;

    for (std::size_t i = 0; i < len; ++i) {
        const char c = src[i];
        const char next = (i + 1 < len) ? src[i + 1] : '\0';

        if (in_block_comment) {
            if (c == '*' && next == '/') {
                in_block_comment = false;
                ++i;
            }
            continue;
        }
        if (in_line_comment) {
            if (c == '\n') {
                in_line_comment = false;
                if (!cur.empty()) {
                    ProcessLegacyCommand(st, cur, depth);
                    cur.clear();
                }
            }
            continue;
        }
        if (!in_quotes) {
            if (c == '/' && next == '*') {
                in_block_comment = true;
                ++i;
                continue;
            }
            if (c == '/' && next == '/') {
                in_line_comment = true;
                ++i;
                continue;
            }
        }
        if (c == '"') {
            in_quotes = !in_quotes;
            cur.push_back(c);
            continue;
        }
        if (!in_quotes && (c == '\n' || c == ';')) {
            if (!cur.empty()) {
                ProcessLegacyCommand(st, cur, depth);
                cur.clear();
            }
            continue;
        }
        cur.push_back(c);
    }
    if (!cur.empty()) {
        ProcessLegacyCommand(st, cur, depth);
    }
}

} // namespace

bool HudImportLegacyBuffer(const hud_host_t *host,
                           const char *base_name,
                           const char *src, std::size_t src_len,
                           hud_profile_t *out_profile,
                           hud_legacy_import_report_t *out_report)
{
    if (!out_profile || !src || src_len == 0) {
        return false;
    }

    hud_legacy_import_report_t local_rep;
    std::memset(&local_rep, 0, sizeof(local_rep));
    hud_legacy_import_report_t *rep = out_report ? out_report : &local_rep;
    std::memset(rep, 0, sizeof(*rep));

    HudProfileInitEmpty(out_profile);
    if (base_name && base_name[0] != '\0') {
        char pname[64];
        std::snprintf(pname, sizeof(pname), "%s (Converted)", base_name);
        CopyStrSafe(out_profile->name, sizeof(out_profile->name), pname);
    } else {
        CopyStrSafe(out_profile->name, sizeof(out_profile->name), "Converted Legacy HUD");
    }
    CopyStrSafe(out_profile->author, sizeof(out_profile->author), "Legacy Converter");
    out_profile->safe_aspect_max = 16.0f / 9.0f;
    out_profile->safe_margin = 0.0f;
    out_profile->editor_grid_size = 2.0f;

    legacy_state_t st;
    InitLegacyState(&st, host, out_profile, rep);
    ExecuteLegacyScript(&st, src, src_len, 0);

    if (out_profile->num_widgets <= 0) {
        std::snprintf(rep->summary, sizeof(rep->summary),
                      "No convertible widgets found in '%s'", base_name ? base_name : "legacy");
        return false;
    }

    HudResolveParents(out_profile);
    if (rep->commands_skipped > 0) {
        std::snprintf(rep->summary, sizeof(rep->summary),
                      "Converted '%s' (%d widgets, %d skipped) - Save As to keep",
                      base_name ? base_name : "legacy", rep->widgets_created, rep->commands_skipped);
    } else {
        std::snprintf(rep->summary, sizeof(rep->summary),
                      "Converted '%s' (%d widgets) - Save As to keep",
                      base_name ? base_name : "legacy", rep->widgets_created);
    }
    return true;
}

bool HudImportLegacyProfile(const hud_host_t *host,
                            const char *base_name,
                            hud_profile_t *out_profile,
                            hud_legacy_import_report_t *out_report)
{
    if (!host || !IsSafeLegacyBaseName(base_name) || !out_profile) {
        return false;
    }
    char path[128];
    const int n = std::snprintf(path, sizeof(path), "huds/%s.hud", base_name);
    if (n <= 0 || (std::size_t)n >= sizeof(path)) {
        return false;
    }
    std::string text;
    if (!LoadHostFileText(host, path, &text)) {
        return false;
    }
    return HudImportLegacyBuffer(host, base_name, text.c_str(), text.size(), out_profile, out_report);
}
