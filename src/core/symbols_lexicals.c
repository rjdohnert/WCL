#include "../include/wcl_internal.h"

void CopyString(char *dest, size_t capacity, const char *src) {
    if (!dest || capacity == 0) return;
    if (!src) { dest[0] = '\0'; return; }
    size_t length = strlen(src);
    if (length >= capacity) length = capacity - 1;
    memcpy(dest, src, length);
    dest[length] = '\0';
}

bool AppendString(char *dest, size_t capacity, const char *src) {
    if (!dest || !src || capacity == 0) return false;
    size_t dest_length = strlen(dest);
    size_t src_length = strlen(src);
    if (dest_length >= capacity || src_length >= capacity - dest_length) return false;
    memcpy(dest + dest_length, src, src_length + 1);
    return true;
}

bool IsSymbolNameChar(unsigned char c) {
    return isalnum(c) || c == '_' || c == '$';
}

bool IsValidSymbolName(const char *name) {
    if (!name || !name[0] || !(isalpha((unsigned char)name[0]) || name[0] == '_' || name[0] == '$')) return false;
    for (const unsigned char *p = (const unsigned char *)name + 1; *p; ++p) {
        if (!IsSymbolNameChar(*p)) return false;
    }
    return true;
}

const char* GetSymbol(ExecutionContext *ctx, const char *name) {
    if (!ctx || !name) return NULL;
    if (_stricmp(name, "$STATUS") == 0) return ctx->GetLogical(ctx, "$STATUS");
    for (int i = 0; i < ctx->symbol_count; ++i) {
        if (_stricmp(ctx->symbols[i].name, name) == 0) return ctx->symbols[i].value;
    }
    return NULL;
}

bool SetSymbol(ExecutionContext *ctx, const char *name, const char *value) {
    if (!ctx || !name || !value || !IsValidSymbolName(name) || _stricmp(name, "$STATUS") == 0 ||
        strlen(name) >= sizeof(ctx->symbols[0].name) ||
        strlen(value) >= sizeof(ctx->symbols[0].value)) {
        return false;
    }
    for (int i = 0; i < ctx->symbol_count; ++i) {
        if (_stricmp(ctx->symbols[i].name, name) == 0) {
            CopyString(ctx->symbols[i].value, sizeof(ctx->symbols[i].value), value);
            return true;
        }
    }
    if (ctx->symbol_count >= WCL_MAX_SYMBOLS) return false;
    CopyString(ctx->symbols[ctx->symbol_count].name, sizeof(ctx->symbols[0].name), name);
    CopyString(ctx->symbols[ctx->symbol_count].value, sizeof(ctx->symbols[0].value), value);
    ctx->symbol_count++;
    return true;
}

bool DeleteSymbol(ExecutionContext *ctx, const char *name) {
    if (!ctx || !name) return false;
    for (int i = 0; i < ctx->symbol_count; ++i) {
        if (_stricmp(ctx->symbols[i].name, name) == 0) {
            for (int j = i; j < ctx->symbol_count - 1; ++j) {
                ctx->symbols[j] = ctx->symbols[j + 1];
            }
            ctx->symbol_count--;
            return true;
        }
    }
    return false;
}

typedef enum LexicalFunction {
    LEXICAL_LENGTH,
    LEXICAL_EXTRACT,
    LEXICAL_LOCATE,
    LEXICAL_ELEMENT,
    LEXICAL_EDIT,
    LEXICAL_SEARCH,
    LEXICAL_ENVIRONMENT,
    LEXICAL_INTEGER,
    LEXICAL_STRING,
    LEXICAL_VERIFY,
    LEXICAL_TIME,
    LEXICAL_GETSYI,
    LEXICAL_GETJPI,
    LEXICAL_GETDVI,
    LEXICAL_FILE_ATTRIBUTES,
    LEXICAL_PARSE,
    LEXICAL_TRNLNM,
    LEXICAL_PRIVILEGE,
    LEXICAL_REGISTRY,
    LEXICAL_TYPE,
    LEXICAL_CVTIME,
    LEXICAL_USER,
    LEXICAL_PROCESS,
    LEXICAL_DIRECTORY,
    LEXICAL_MODE,
    LEXICAL_MESSAGE,
    LEXICAL_FAO,
    LEXICAL_CVUI,
    LEXICAL_CVSI,
    LEXICAL_UNIQUE,
    LEXICAL_GETQUI,
    LEXICAL_CLOUD,
    LEXICAL_JSON,
    LEXICAL_MATCH_WILD,
    LEXICAL_EXISTS,
    LEXICAL_DEVICE,
    LEXICAL_PID,
    LEXICAL_DELTA_TIME,
    LEXICAL_CLIPBOARD,
    LEXICAL_REPLACE,
    LEXICAL_TRIM,
    LEXICAL_SPLIT_COUNT,
    LEXICAL_REGEX_MATCH,
    LEXICAL_REGEX_REPLACE,
    LEXICAL_CSV,
    LEXICAL_HASH,
    LEXICAL_READ_LINE,
    LEXICAL_LINE_COUNT,
    LEXICAL_REALPATH,
    LEXICAL_FILE_SIZE,
    LEXICAL_TEMP,
    LEXICAL_BASE64,
    LEXICAL_URLENCODE,
    LEXICAL_RANDOM,
    LEXICAL_GETENV,
    LEXICAL_HOSTNAME,
    LEXICAL_RESOLVE,
    LEXICAL_TIMESTAMP,
    LEXICAL_CONTEXT,
    LEXICAL_CSID,
    LEXICAL_SETPRV,
    LEXICAL_LOWER,
    LEXICAL_UPPER,
    LEXICAL_STARTSWITH,
    LEXICAL_ENDSWITH,
    LEXICAL_CONTAINS,
    LEXICAL_REVERSE,
    LEXICAL_PAD,
    LEXICAL_REPEAT,
    LEXICAL_INDEX,
    LEXICAL_IS_DIR,
    LEXICAL_IS_FILE,
    LEXICAL_BASENAME,
    LEXICAL_DIRNAME,
    LEXICAL_EXTNAME,
    LEXICAL_JOIN_PATH,
    LEXICAL_READ_ALL,
    LEXICAL_FILE_TIME,
    LEXICAL_DISK_FREE,
    LEXICAL_DISK_TOTAL,
    LEXICAL_HEX,
    LEXICAL_DEC,
    LEXICAL_MIN,
    LEXICAL_MAX,
    LEXICAL_ABS,
    LEXICAL_CLAMP,
    LEXICAL_URLDECODE,
    LEXICAL_HTML_ESCAPE,
    LEXICAL_IS_ADMIN,
    LEXICAL_EXIT_CODE,
    LEXICAL_OS_VERSION,
    LEXICAL_ARCH,
    LEXICAL_SHA256_STR
} LexicalFunction;

bool ExpandSymbolsInternal(ExecutionContext *ctx, const char *source, char *dest,
    size_t capacity, int depth);
static bool EvaluateNumericExpression(const char *text, long long *value);

bool ParseLexicalInteger(const char *text, long long *value) {
    while (isspace((unsigned char)*text)) text++;
    if (!*text) return false;
    errno = 0;
    char *end = NULL;
    long long parsed = strtoll(text, &end, 10);
    if (errno == ERANGE || end == text) return false;
    while (isspace((unsigned char)*end)) end++;
    if (*end) return false;
    *value = parsed;
    return true;
}

bool IsQuotedLexicalArgument(const char *source) {
    while (isspace((unsigned char)*source)) source++;
    size_t length = strlen(source);
    while (length && isspace((unsigned char)source[length - 1])) length--;
    return length >= 2 && source[0] == '"' && source[length - 1] == '"';
}

static bool BeginsNumericExpression(const char *text) {
    while (isspace((unsigned char)*text)) text++;
    return isdigit((unsigned char)*text) || *text == '+' || *text == '-' || *text == '(';
}

bool ParseLexicalArguments(const char *open_paren, char arguments[WCL_MAX_LEXICAL_ARGS][WCL_MAX_INPUT],
    int *argument_count, const char **after_function) {
    const char *start = open_paren + 1;
    const char *cursor = start;
    int nesting = 1;
    bool quoted = false;
    *argument_count = 0;

    while (*cursor) {
        if (*cursor == '"') {
            if (quoted && cursor[1] == '"') {
                cursor += 2;
                continue;
            }
            quoted = !quoted;
            cursor++;
            continue;
        }
        if (!quoted && *cursor == '(') {
            nesting++;
            cursor++;
            continue;
        }
        if (!quoted && *cursor == ')') {
            if (--nesting == 0) {
                if (*argument_count >= WCL_MAX_LEXICAL_ARGS) return false;
                size_t length = (size_t)(cursor - start);
                if (length >= WCL_MAX_INPUT) return false;
                memcpy(arguments[*argument_count], start, length);
                arguments[*argument_count][length] = '\0';
                if (length || *argument_count > 0) (*argument_count)++;
                *after_function = cursor + 1;
                return true;
            }
            cursor++;
            continue;
        }
        if (!quoted && *cursor == ',' && nesting == 1) {
            if (*argument_count >= WCL_MAX_LEXICAL_ARGS - 1) return false;
            size_t length = (size_t)(cursor - start);
            if (length >= WCL_MAX_INPUT) return false;
            memcpy(arguments[*argument_count], start, length);
            arguments[*argument_count][length] = '\0';
            (*argument_count)++;
            start = cursor + 1;
        }
        cursor++;
    }
    return false;
}

bool ExpandLexicalArgument(ExecutionContext *ctx, const char *source, char *value,
    size_t capacity, int depth) {
    while (isspace((unsigned char)*source)) source++;
    size_t length = strlen(source);
    while (length && isspace((unsigned char)source[length - 1])) length--;
    bool quoted = length >= 2 && source[0] == '"' && source[length - 1] == '"';
    if (quoted) {
        source++;
        length -= 2;
    }

    char unquoted[WCL_MAX_INPUT];
    size_t written = 0;
    for (size_t i = 0; i < length; ++i) {
        if (quoted && source[i] == '"' && i + 1 < length && source[i + 1] == '"') i++;
        if (written + 1 >= sizeof(unquoted)) return false;
        unquoted[written++] = source[i];
    }
    unquoted[written] = '\0';
    return ExpandSymbolsInternal(ctx, unquoted, value, capacity, depth + 1);
}

bool ApplyLexicalEdit(char *value, const char *edit_list) {
    char edits[WCL_MAX_INPUT];
    CopyString(edits, sizeof(edits), edit_list);
    char *cursor = edits;
    while (*cursor) {
        while (*cursor && (isspace((unsigned char)*cursor) || *cursor == ',')) cursor++;
        if (!*cursor) break;
        char *end = cursor;
        while (*end && !isspace((unsigned char)*end) && *end != ',') end++;
        char saved = *end;
        *end = '\0';

        if (_stricmp(cursor, "UPCASE") == 0 || _stricmp(cursor, "UPPERCASE") == 0) {
            for (char *p = value; *p; ++p) *p = (char)toupper((unsigned char)*p);
        } else if (_stricmp(cursor, "LOWERCASE") == 0) {
            for (char *p = value; *p; ++p) *p = (char)tolower((unsigned char)*p);
        } else if (_stricmp(cursor, "TRIM") == 0) {
            char *first = value;
            while (*first && isspace((unsigned char)*first)) first++;
            if (first != value) memmove(value, first, strlen(first) + 1);
            size_t length = strlen(value);
            while (length && isspace((unsigned char)value[length - 1])) value[--length] = '\0';
        } else if (_stricmp(cursor, "COLLAPSE") == 0) {
            char *read = value;
            char *write = value;
            while (*read) {
                if (!isspace((unsigned char)*read)) *write++ = *read;
                read++;
            }
            *write = '\0';
        } else if (_stricmp(cursor, "COMPRESS") == 0) {
            char *read = value;
            char *write = value;
            bool previous_space = false;
            while (*read) {
                bool space = isspace((unsigned char)*read) != 0;
                if (!space || !previous_space) *write++ = space ? ' ' : *read;
                previous_space = space;
                read++;
            }
            *write = '\0';
        } else if (_stricmp(cursor, "UNCOMMENT") == 0) {
            char *comment = strchr(value, '!');
            if (comment) *comment = '\0';
        } else {
            return false;
        }

        *end = saved;
        cursor = end;
    }
    return true;
}

bool EvaluateLexicalEnvironment(ExecutionContext *ctx, const char *item,
    char *result, size_t capacity) {
    if (_stricmp(item, "DEFAULT") == 0) {
        DWORD length = GetCurrentDirectoryA((DWORD)capacity, result);
        return length > 0 && length < capacity;
    }
    if (_stricmp(item, "PROMPT") == 0) {
        CopyString(result, capacity, ctx->current_prompt);
        return strlen(ctx->current_prompt) < capacity;
    }
    if (_stricmp(item, "PROCEDURE") == 0) {
        const char *procedure = ctx->script_depth > 0 ?
            ctx->procedure_paths[ctx->script_depth - 1] : "";
        CopyString(result, capacity, procedure);
        return strlen(procedure) < capacity;
    }
    if (_stricmp(item, "VERIFY_PROCEDURE") == 0 ||
        _stricmp(item, "VERIFY_IMAGE") == 0) {
        int length = snprintf(result, capacity, "%d",
            _stricmp(item, "VERIFY_PROCEDURE") == 0 ?
                (ctx->verify_procedure ? 1 : 0) : (ctx->verify_image ? 1 : 0));
        return length >= 0 && (size_t)length < capacity;
    }
    if (_stricmp(item, "INTERACTIVE") == 0 || _stricmp(item, "JOBTYPE") == 0) {
        DWORD console_mode;
        bool interactive = ctx->hConsoleIn != INVALID_HANDLE_VALUE &&
            GetConsoleMode(ctx->hConsoleIn, &console_mode) != 0;
        CopyString(result, capacity, _stricmp(item, "JOBTYPE") == 0 ?
            (interactive ? "INTERACTIVE" : "BATCH") : (interactive ? "TRUE" : "FALSE"));
        return strlen(result) < capacity;
    }
    return false;
}

/* --- Helper routines for extended WCL lexicals --- */
static bool LexIsWordChar(unsigned char c) { return isalnum(c) || c == '_'; }

static size_t LexAtomLen(const char *p) {
    if (!*p) return 0;
    if (*p == '\\' && p[1]) return 2;
    if (*p == '[') {
        size_t i = 1;
        if (p[i] == '^') i++;
        if (p[i] == ']') i++;
        while (p[i] && p[i] != ']') {
            if (p[i] == '\\' && p[i + 1]) i += 2;
            else i++;
        }
        return (p[i] == ']') ? i + 1 : 1;
    }
    return 1;
}

static bool LexMatchAtom(const char *atom, size_t alen, char ch) {
    unsigned char uc = (unsigned char)ch;
    if (uc == '\0' || ch == '\n' || ch == '\r') return false;
    if (alen == 1 && atom[0] == '.') return true;
    if (alen == 2 && atom[0] == '\\') {
        switch (atom[1]) {
            case 'd': return isdigit(uc) != 0;
            case 'D': return isdigit(uc) == 0;
            case 'w': return LexIsWordChar(uc);
            case 'W': return !LexIsWordChar(uc);
            case 's': return isspace(uc) != 0;
            case 'S': return isspace(uc) == 0;
            default:  return atom[1] == ch;
        }
    }
    if (alen >= 2 && atom[0] == '[' && atom[alen - 1] == ']') {
        bool neg = false;
        size_t i = 1;
        if (i < alen - 1 && atom[i] == '^') { neg = true; i++; }
        bool found = false;
        while (i < alen - 1) {
            char c1 = atom[i++];
            if (c1 == '\\' && i < alen - 1) c1 = atom[i++];
            if (i + 1 < alen - 1 && atom[i] == '-') {
                i++;
                char c2 = atom[i++];
                if (c2 == '\\' && i < alen - 1) c2 = atom[i++];
                if (ch >= c1 && ch <= c2) found = true;
            } else if (c1 == ch) {
                found = true;
            }
        }
        return neg ? !found : found;
    }
    return atom[0] == ch;
}

static bool LexRegexHere(const char *pat, const char *text, const char **end_out) {
    while (*pat) {
        if (*pat == '$' && pat[1] == '\0') {
            if (*text == '\0' || *text == '\r' || *text == '\n') {
                if (end_out) *end_out = text;
                return true;
            }
            return false;
        }
        size_t alen = LexAtomLen(pat);
        if (alen == 0) return false;
        char quant = pat[alen];
        if (quant == '*' || quant == '+' || quant == '?') {
            const char *rest = pat + alen + 1;
            if (quant == '?') {
                if (LexMatchAtom(pat, alen, *text) && LexRegexHere(rest, text + 1, end_out)) return true;
                return LexRegexHere(rest, text, end_out);
            }
            size_t min_reps = (quant == '+') ? 1 : 0;
            size_t count = 0;
            while (LexMatchAtom(pat, alen, text[count])) count++;
            while (count >= min_reps) {
                if (LexRegexHere(rest, text + count, end_out)) return true;
                if (count == 0) break;
                count--;
            }
            return false;
        }
        if (!LexMatchAtom(pat, alen, *text)) return false;
        pat += alen;
        text++;
    }
    if (end_out) *end_out = text;
    return true;
}

static bool LexRegexFind(const char *text, size_t offset, const char *pat, size_t *mstart, size_t *mlen) {
    size_t tlen = strlen(text);
    if (offset > tlen) return false;
    if (pat[0] == '^') {
        if (offset != 0) return false;
        const char *end = NULL;
        if (LexRegexHere(pat + 1, text, &end)) {
            *mstart = 0;
            *mlen = (size_t)(end - text);
            return true;
        }
        return false;
    }
    for (size_t i = offset; i <= tlen; ++i) {
        const char *end = NULL;
        if (LexRegexHere(pat, text + i, &end)) {
            *mstart = i;
            *mlen = (size_t)(end - (text + i));
            return true;
        }
    }
    return false;
}

static bool LexBase64Encode(const unsigned char *in, size_t len, char *out, size_t cap) {
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < len; i += 3) {
        unsigned int v = ((unsigned int)in[i]) << 16;
        if (i + 1 < len) v |= ((unsigned int)in[i + 1]) << 8;
        if (i + 2 < len) v |= (unsigned int)in[i + 2];
        if (o + 4 >= cap) return false;
        out[o++] = tbl[(v >> 18) & 0x3F];
        out[o++] = tbl[(v >> 12) & 0x3F];
        out[o++] = (i + 1 < len) ? tbl[(v >> 6) & 0x3F] : '=';
        out[o++] = (i + 2 < len) ? tbl[v & 0x3F] : '=';
    }
    if (o >= cap) return false;
    out[o] = '\0';
    return true;
}

static int LexB64Val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static bool LexBase64Decode(const char *in, char *out, size_t cap) {
    size_t o = 0;
    int buf[4];
    int n = 0;
    for (const char *p = in; *p; ++p) {
        if (isspace((unsigned char)*p)) continue;
        if (*p == '=') {
            buf[n++] = -2;
        } else {
            int v = LexB64Val(*p);
            if (v < 0) return false;
            buf[n++] = v;
        }
        if (n == 4) {
            if (buf[0] < 0 || buf[1] < 0) return false;
            if (o + 1 >= cap) return false;
            out[o++] = (char)((buf[0] << 2) | (buf[1] >> 4));
            if (buf[2] >= 0) {
                if (o + 1 >= cap) return false;
                out[o++] = (char)(((buf[1] & 0x0F) << 4) | (buf[2] >> 2));
                if (buf[3] >= 0) {
                    if (o + 1 >= cap) return false;
                    out[o++] = (char)(((buf[2] & 0x03) << 6) | buf[3]);
                }
            }
            n = 0;
        }
    }
    out[o] = '\0';
    return true;
}

typedef LONG (WINAPI *PFN_BCryptOpenAlgorithmProvider)(PVOID*, LPCWSTR, LPCWSTR, ULONG);
typedef LONG (WINAPI *PFN_BCryptCloseAlgorithmProvider)(PVOID, ULONG);
typedef LONG (WINAPI *PFN_BCryptGetProperty)(PVOID, LPCWSTR, PUCHAR, ULONG, ULONG*, ULONG);
typedef LONG (WINAPI *PFN_BCryptCreateHash)(PVOID, PVOID*, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
typedef LONG (WINAPI *PFN_BCryptHashData)(PVOID, PUCHAR, ULONG, ULONG);
typedef LONG (WINAPI *PFN_BCryptFinishHash)(PVOID, PUCHAR, ULONG, ULONG);
typedef LONG (WINAPI *PFN_BCryptDestroyHash)(PVOID);
typedef LONG (WINAPI *PFN_BCryptGenRandom)(PVOID, PUCHAR, ULONG, ULONG);

static bool LexHashFile(const char *path, const char *alg_name, char *hex_out, size_t hex_cap) {
    LPCWSTR walg = L"SHA256";
    if (alg_name && alg_name[0]) {
        if (_stricmp(alg_name, "SHA256") == 0) walg = L"SHA256";
        else if (_stricmp(alg_name, "SHA1") == 0) walg = L"SHA1";
        else if (_stricmp(alg_name, "MD5") == 0) walg = L"MD5";
        else if (_stricmp(alg_name, "SHA512") == 0) walg = L"SHA512";
        else return false;
    }
    FILE *f = NULL;
    if (fopen_s(&f, path, "rb") != 0 || !f) return false;

    HMODULE hB = LoadLibraryA("bcrypt.dll");
    if (!hB) { fclose(f); return false; }
    PFN_BCryptOpenAlgorithmProvider pOpen = (PFN_BCryptOpenAlgorithmProvider)GetProcAddress(hB, "BCryptOpenAlgorithmProvider");
    PFN_BCryptCloseAlgorithmProvider pClose = (PFN_BCryptCloseAlgorithmProvider)GetProcAddress(hB, "BCryptCloseAlgorithmProvider");
    PFN_BCryptGetProperty pGetProp = (PFN_BCryptGetProperty)GetProcAddress(hB, "BCryptGetProperty");
    PFN_BCryptCreateHash pCreate = (PFN_BCryptCreateHash)GetProcAddress(hB, "BCryptCreateHash");
    PFN_BCryptHashData pData = (PFN_BCryptHashData)GetProcAddress(hB, "BCryptHashData");
    PFN_BCryptFinishHash pFinish = (PFN_BCryptFinishHash)GetProcAddress(hB, "BCryptFinishHash");
    PFN_BCryptDestroyHash pDestroy = (PFN_BCryptDestroyHash)GetProcAddress(hB, "BCryptDestroyHash");
    if (!pOpen || !pClose || !pGetProp || !pCreate || !pData || !pFinish || !pDestroy) {
        FreeLibrary(hB);
        fclose(f);
        return false;
    }

    PVOID hAlg = NULL, hHash = NULL;
    bool ok = false;
    if (pOpen(&hAlg, walg, NULL, 0) == 0) {
        ULONG obj_len = 0, hash_len = 0, res = 0;
        if (pGetProp(hAlg, L"ObjectLength", (PUCHAR)&obj_len, sizeof(obj_len), &res, 0) == 0 &&
            pGetProp(hAlg, L"HashDigestLength", (PUCHAR)&hash_len, sizeof(hash_len), &res, 0) == 0 &&
            hash_len * 2 + 1 <= hex_cap) {
            PUCHAR obj = (PUCHAR)malloc(obj_len);
            PUCHAR digest = (PUCHAR)malloc(hash_len);
            if (obj && digest && pCreate(hAlg, &hHash, obj, obj_len, NULL, 0, 0) == 0) {
                unsigned char buf[8192];
                size_t n;
                bool read_ok = true;
                while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
                    if (pData(hHash, buf, (ULONG)n, 0) != 0) { read_ok = false; break; }
                }
                if (read_ok && !ferror(f) && pFinish(hHash, digest, hash_len, 0) == 0) {
                    static const char hd[] = "0123456789abcdef";
                    for (ULONG i = 0; i < hash_len; ++i) {
                        hex_out[i * 2] = hd[(digest[i] >> 4) & 0xF];
                        hex_out[i * 2 + 1] = hd[digest[i] & 0xF];
                    }
                    hex_out[hash_len * 2] = '\0';
                    ok = true;
                }
                pDestroy(hHash);
            }
            free(obj);
            free(digest);
        }
        pClose(hAlg, 0);
    }
    FreeLibrary(hB);
    fclose(f);
    return ok;
}

static bool LexHashBytes(const unsigned char *data, size_t data_len, LPCWSTR walg, char *hex_out, size_t hex_cap) {
    HMODULE hB = LoadLibraryA("bcrypt.dll");
    if (!hB) return false;
    PFN_BCryptOpenAlgorithmProvider pOpen = (PFN_BCryptOpenAlgorithmProvider)GetProcAddress(hB, "BCryptOpenAlgorithmProvider");
    PFN_BCryptCloseAlgorithmProvider pClose = (PFN_BCryptCloseAlgorithmProvider)GetProcAddress(hB, "BCryptCloseAlgorithmProvider");
    PFN_BCryptGetProperty pGetProp = (PFN_BCryptGetProperty)GetProcAddress(hB, "BCryptGetProperty");
    PFN_BCryptCreateHash pCreate = (PFN_BCryptCreateHash)GetProcAddress(hB, "BCryptCreateHash");
    PFN_BCryptHashData pData = (PFN_BCryptHashData)GetProcAddress(hB, "BCryptHashData");
    PFN_BCryptFinishHash pFinish = (PFN_BCryptFinishHash)GetProcAddress(hB, "BCryptFinishHash");
    PFN_BCryptDestroyHash pDestroy = (PFN_BCryptDestroyHash)GetProcAddress(hB, "BCryptDestroyHash");
    if (!pOpen || !pClose || !pGetProp || !pCreate || !pData || !pFinish || !pDestroy) {
        FreeLibrary(hB);
        return false;
    }
    PVOID hAlg = NULL, hHash = NULL;
    bool ok = false;
    if (pOpen(&hAlg, walg, NULL, 0) == 0) {
        ULONG obj_len = 0, hash_len = 0, res = 0;
        if (pGetProp(hAlg, L"ObjectLength", (PUCHAR)&obj_len, sizeof(obj_len), &res, 0) == 0 &&
            pGetProp(hAlg, L"HashDigestLength", (PUCHAR)&hash_len, sizeof(hash_len), &res, 0) == 0 &&
            hash_len * 2 + 1 <= hex_cap) {
            PUCHAR obj = (PUCHAR)malloc(obj_len);
            PUCHAR digest = (PUCHAR)malloc(hash_len);
            if (obj && digest && pCreate(hAlg, &hHash, obj, obj_len, NULL, 0, 0) == 0) {
                if ((data_len == 0 || pData(hHash, (PUCHAR)data, (ULONG)data_len, 0) == 0) &&
                    pFinish(hHash, digest, hash_len, 0) == 0) {
                    static const char hd[] = "0123456789abcdef";
                    for (ULONG i = 0; i < hash_len; ++i) {
                        hex_out[i * 2] = hd[(digest[i] >> 4) & 0xF];
                        hex_out[i * 2 + 1] = hd[digest[i] & 0xF];
                    }
                    hex_out[hash_len * 2] = '\0';
                    ok = true;
                }
                pDestroy(hHash);
            }
            free(obj);
            free(digest);
        }
        pClose(hAlg, 0);
    }
    FreeLibrary(hB);
    return ok;
}

static int LexHexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool EvaluateLexicalFunction(ExecutionContext *ctx, LexicalFunction function,
    char arguments[WCL_MAX_LEXICAL_ARGS][WCL_MAX_INPUT], int argument_count, char *result, size_t capacity, int depth) {
    char values[WCL_MAX_LEXICAL_ARGS][WCL_MAX_INPUT];
    for (int i = 0; i < argument_count; ++i) {
        if (!ExpandLexicalArgument(ctx, arguments[i], values[i], sizeof(values[i]), depth)) return false;
    }

    long long first;
    if (function == LEXICAL_VERIFY && argument_count <= 2) {
        bool previous = ctx->verify_procedure;
        for (int i = 0; i < argument_count; ++i) {
            if (!values[i][0]) continue;
            long long setting;
            if (!ParseLexicalInteger(values[i], &setting) || (setting != 0 && setting != 1)) return false;
            if (i == 0) ctx->verify_procedure = setting != 0;
            else ctx->verify_image = setting != 0;
        }
        int length = snprintf(result, capacity, "%d", previous ? 1 : 0);
        return length >= 0 && (size_t)length < capacity;
    }
    if (function == LEXICAL_LENGTH && argument_count == 1) {
        int length = snprintf(result, capacity, "%zu", strlen(values[0]));
        return length >= 0 && (size_t)length < capacity;
    }
    if (function == LEXICAL_EXTRACT && argument_count == 3) {
        long long start;
        long long count;
        if (!ParseLexicalInteger(values[0], &start) || !ParseLexicalInteger(values[1], &count) ||
            start < 0 || count < 0) return false;
        size_t value_length = strlen(values[2]);
        size_t offset = (unsigned long long)start > value_length ? value_length : (size_t)start;
        size_t available = value_length - offset;
        size_t result_length = (unsigned long long)count > available ? available : (size_t)count;
        if (result_length >= capacity) return false;
        memcpy(result, values[2] + offset, result_length);
        result[result_length] = '\0';
        return true;
    }
    if (function == LEXICAL_LOCATE && argument_count == 2) {
        const char *found = strstr(values[1], values[0]);
        size_t offset = found ? (size_t)(found - values[1]) : strlen(values[1]);
        int length = snprintf(result, capacity, "%zu", offset);
        return length >= 0 && (size_t)length < capacity;
    }
    if (function == LEXICAL_ELEMENT && argument_count == 3) {
        if (!ParseLexicalInteger(values[0], &first) || first < 0 || !values[1][0]) return false;
        const char *element = values[2];
        long long index = 0;
        while (index < first) {
            const char *delimiter = strstr(element, values[1]);
            if (!delimiter) {
                CopyString(result, capacity, values[1]);
                return strlen(values[1]) < capacity;
            }
            element = delimiter + strlen(values[1]);
            index++;
        }
        const char *delimiter = strstr(element, values[1]);
        size_t length = delimiter ? (size_t)(delimiter - element) : strlen(element);
        if (length >= capacity) return false;
        memcpy(result, element, length);
        result[length] = '\0';
        return true;
    }
    if (function == LEXICAL_EDIT && argument_count == 2) {
        if (strlen(values[0]) >= capacity) return false;
        CopyString(result, capacity, values[0]);
        return ApplyLexicalEdit(result, values[1]);
    }
    if (function == LEXICAL_SEARCH && (argument_count == 1 || argument_count == 2)) {
        long long stream_id = 0;
        if (argument_count == 2 &&
            (!ParseLexicalInteger(values[1], &stream_id) ||
             stream_id < 0 || stream_id >= WCL_MAX_SEARCH_STREAMS)) return false;
        return GetLexicalSearchResult(ctx, values[0], (int)stream_id, result, capacity);
    }
    if (function == LEXICAL_ENVIRONMENT && argument_count == 1) {
        return EvaluateLexicalEnvironment(ctx, values[0], result, capacity);
    }
    if (function == LEXICAL_INTEGER && argument_count == 1) {
        long long value;
        if (!EvaluateNumericExpression(values[0], &value) || value < INT_MIN || value > INT_MAX) return false;
        int length = snprintf(result, capacity, "%lld", value);
        return length >= 0 && (size_t)length < capacity;
    }
    if (function == LEXICAL_STRING && argument_count == 1) {
        long long value;
        if (IsQuotedLexicalArgument(arguments[0])) {
            if (strlen(values[0]) >= capacity) return false;
            CopyString(result, capacity, values[0]);
            return true;
        }
        if (EvaluateNumericExpression(values[0], &value)) {
            if (value < INT_MIN || value > INT_MAX) return false;
            int length = snprintf(result, capacity, "%lld", value);
            return length >= 0 && (size_t)length < capacity;
        }
        if (BeginsNumericExpression(values[0])) return false;
        if (strlen(values[0]) >= capacity) return false;
        CopyString(result, capacity, values[0]);
        return true;
    }
    if (function == LEXICAL_TIME) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        const char *months[] = { "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC" };
        snprintf(result, capacity, "%02d-%s-%04d %02d:%02d:%02d.%02d",
            st.wDay, months[st.wMonth - 1], st.wYear, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds / 10);
        return true;
    }
    if (function == LEXICAL_GETSYI && argument_count >= 1) {
        const char *item = values[0];
        if (_stricmp(item, "NODENAME") == 0 || _stricmp(item, "NODE") == 0) {
            char node[MAX_COMPUTERNAME_LENGTH + 1] = "unknown";
            DWORD len = sizeof(node);
            GetComputerNameA(node, &len);
            CopyString(result, capacity, node);
            return true;
        }
        if (_stricmp(item, "VERSION") == 0 || _stricmp(item, "OS") == 0) {
            CopyString(result, capacity, "Windows");
            return true;
        }
        if (_stricmp(item, "CPU_COUNT") == 0 || _stricmp(item, "PROCCNT") == 0) {
            SYSTEM_INFO si;
            GetSystemInfo(&si);
            snprintf(result, capacity, "%lu", (unsigned long)si.dwNumberOfProcessors);
            return true;
        }
        if (_stricmp(item, "TOTAL_PHYSICAL_MEM") == 0 || _stricmp(item, "MEM_MB") == 0) {
            MEMORYSTATUSEX mem;
            mem.dwLength = sizeof(mem);
            GlobalMemoryStatusEx(&mem);
            snprintf(result, capacity, "%llu", mem.ullTotalPhys / (1024 * 1024));
            return true;
        }
        if (_stricmp(item, "FREE_RAM_MB") == 0 || _stricmp(item, "AVAIL_MEM") == 0) {
            MEMORYSTATUSEX mem;
            mem.dwLength = sizeof(mem);
            GlobalMemoryStatusEx(&mem);
            snprintf(result, capacity, "%llu", mem.ullAvailPhys / (1024 * 1024));
            return true;
        }
        if (_stricmp(item, "UPTIME") == 0) {
            ULONGLONG up_sec = GetTickCount64() / 1000;
            unsigned long days = (unsigned long)(up_sec / 86400);
            unsigned long hours = (unsigned long)((up_sec % 86400) / 3600);
            unsigned long mins = (unsigned long)((up_sec % 3600) / 60);
            unsigned long secs = (unsigned long)(up_sec % 60);
            snprintf(result, capacity, "%lu-%02lu:%02lu:%02lu", days, hours, mins, secs);
            return true;
        }
        if (_stricmp(item, "ARCH") == 0 || _stricmp(item, "HW_MODEL") == 0) {
            #if defined(_M_AMD64) || defined(__x86_64__)
            CopyString(result, capacity, "x86_64");
            #elif defined(_M_ARM64) || defined(__aarch64__)
            CopyString(result, capacity, "ARM64");
            #else
            CopyString(result, capacity, "x86");
            #endif
            return true;
        }
        CopyString(result, capacity, "");
        return true;
    }
    if (function == LEXICAL_GETJPI && argument_count >= 1) {
        DWORD pid = GetCurrentProcessId();
        const char *item = values[0];
        if (argument_count >= 2) {
            item = values[1];
            if (values[0][0]) {
                long long parsed_pid = 0;
                if (ParseLexicalInteger(values[0], &parsed_pid) && parsed_pid > 0) {
                    pid = (DWORD)parsed_pid;
                }
            }
        }
        if (_stricmp(item, "PID") == 0) {
            snprintf(result, capacity, "%08lX", (unsigned long)pid);
            return true;
        }
        if (_stricmp(item, "USERNAME") == 0) {
            char user[64] = "unknown";
            DWORD ulen = sizeof(user);
            GetUserNameA(user, &ulen);
            CopyString(result, capacity, user);
            return true;
        }
        if (_stricmp(item, "IMAGENAME") == 0 || _stricmp(item, "IMAGE_NAME") == 0) {
            char img[MAX_PATH] = "wcl.exe";
            GetModuleFileNameA(NULL, img, sizeof(img));
            char *p = strrchr(img, '\\');
            CopyString(result, capacity, p ? p + 1 : img);
            return true;
        }
        if (_stricmp(item, "WSSIZE") == 0 || _stricmp(item, "WSPEAK") == 0) {
            PROCESS_MEMORY_COUNTERS pmc;
            pmc.cb = sizeof(pmc);
            HANDLE hProc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
            if (hProc) {
                if (K32GetProcessMemoryInfo(hProc, &pmc, sizeof(pmc))) {
                    unsigned long long bytes = (_stricmp(item, "WSPEAK") == 0) ?
                        pmc.PeakWorkingSetSize : pmc.WorkingSetSize;
                    snprintf(result, capacity, "%llu", bytes / 1024);
                }
                CloseHandle(hProc);
                return true;
            }
            CopyString(result, capacity, "0");
            return true;
        }
        if (_stricmp(item, "CPU_TIME") == 0) {
            HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (hProc) {
                FILETIME create, exit, kernel, user;
                if (GetProcessTimes(hProc, &create, &exit, &kernel, &user)) {
                    ULARGE_INTEGER k, u;
                    k.LowPart = kernel.dwLowDateTime; k.HighPart = kernel.dwHighDateTime;
                    u.LowPart = user.dwLowDateTime; u.HighPart = user.dwHighDateTime;
                    snprintf(result, capacity, "%llu", (k.QuadPart + u.QuadPart) / 10000);
                    CloseHandle(hProc);
                    return true;
                }
                CloseHandle(hProc);
            }
            CopyString(result, capacity, "0");
            return true;
        }
        if (_stricmp(item, "MEM_BYTES") == 0) {
            PROCESS_MEMORY_COUNTERS pmc;
            pmc.cb = sizeof(pmc);
            HANDLE hProc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
            if (hProc) {
                if (K32GetProcessMemoryInfo(hProc, &pmc, sizeof(pmc))) {
                    snprintf(result, capacity, "%llu", (unsigned long long)pmc.WorkingSetSize);
                }
                CloseHandle(hProc);
                return true;
            }
            CopyString(result, capacity, "0");
            return true;
        }
        if (_stricmp(item, "HANDLES") == 0) {
            HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (hProc) {
                DWORD hCount = 0;
                if (GetProcessHandleCount(hProc, &hCount)) {
                    snprintf(result, capacity, "%lu", (unsigned long)hCount);
                    CloseHandle(hProc);
                    return true;
                }
                CloseHandle(hProc);
            }
            CopyString(result, capacity, "0");
            return true;
        }
        CopyString(result, capacity, "");
        return true;
    }
    if (function == LEXICAL_GETDVI && argument_count >= 2) {
        const char *dev = values[0];
        const char *item = values[1];
        char root[8] = "C:\\";
        if (dev[0] && isalpha((unsigned char)dev[0])) {
            root[0] = dev[0];
            root[1] = ':';
            root[2] = '\\';
            root[3] = '\0';
        }
        if (_stricmp(item, "FREE_MB") == 0 || _stricmp(item, "FREEBLOCKS") == 0) {
            ULARGE_INTEGER free_b, total_b, avail_b;
            if (GetDiskFreeSpaceExA(root, &avail_b, &total_b, &free_b)) {
                if (_stricmp(item, "FREEBLOCKS") == 0)
                    snprintf(result, capacity, "%llu", free_b.QuadPart / 512);
                else
                    snprintf(result, capacity, "%llu", free_b.QuadPart / (1024 * 1024));
                return true;
            }
            CopyString(result, capacity, "0");
            return true;
        }
        if (_stricmp(item, "TOTAL_MB") == 0 || _stricmp(item, "MAXBLOCK") == 0) {
            ULARGE_INTEGER free_b, total_b, avail_b;
            if (GetDiskFreeSpaceExA(root, &avail_b, &total_b, &free_b)) {
                if (_stricmp(item, "MAXBLOCK") == 0)
                    snprintf(result, capacity, "%llu", total_b.QuadPart / 512);
                else
                    snprintf(result, capacity, "%llu", total_b.QuadPart / (1024 * 1024));
                return true;
            }
            CopyString(result, capacity, "0");
            return true;
        }
        if (_stricmp(item, "FS_TYPE") == 0) {
            char fs[32] = "NTFS";
            GetVolumeInformationA(root, NULL, 0, NULL, NULL, NULL, fs, sizeof(fs));
            CopyString(result, capacity, fs);
            return true;
        }
        if (_stricmp(item, "MOUNTED") == 0) {
            UINT dt = GetDriveTypeA(root);
            CopyString(result, capacity, (dt != DRIVE_NO_ROOT_DIR && dt != DRIVE_UNKNOWN) ? "TRUE" : "FALSE");
            return true;
        }
        CopyString(result, capacity, "");
        return true;
    }
    if (function == LEXICAL_FILE_ATTRIBUTES && argument_count >= 2) {
        const char *filepath = values[0];
        const char *item = values[1];
        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (GetFileAttributesExA(filepath, GetFileExInfoStandard, &fad)) {
            if (_stricmp(item, "EOF") == 0 || _stricmp(item, "SIZE") == 0) {
                ULARGE_INTEGER sz;
                sz.LowPart = fad.nFileSizeLow;
                sz.HighPart = fad.nFileSizeHigh;
                snprintf(result, capacity, "%llu", sz.QuadPart);
                return true;
            }
            if (_stricmp(item, "SIZE_KB") == 0) {
                ULARGE_INTEGER sz;
                sz.LowPart = fad.nFileSizeLow;
                sz.HighPart = fad.nFileSizeHigh;
                snprintf(result, capacity, "%llu", sz.QuadPart / 1024);
                return true;
            }
            if (_stricmp(item, "DIRECTORY") == 0) {
                CopyString(result, capacity, (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? "TRUE" : "FALSE");
                return true;
            }
            if (_stricmp(item, "READONLY") == 0) {
                CopyString(result, capacity, (fad.dwFileAttributes & FILE_ATTRIBUTE_READONLY) ? "TRUE" : "FALSE");
                return true;
            }
        }
        CopyString(result, capacity, "");
        return true;
    }
    if (function == LEXICAL_PARSE && argument_count >= 1) {
        char norm_spec[MAX_PATH];
        if (!ResolveFileSpecification(ctx, values[0], false, norm_spec, sizeof(norm_spec))) {
            CopyString(norm_spec, sizeof(norm_spec), values[0]);
        }
        const char *field = (argument_count >= 2 && values[1][0]) ? values[1] : "";
        char full[MAX_PATH];
        if (norm_spec[0] == '\\' && norm_spec[1] == '\\') {
            CopyString(full, sizeof(full), norm_spec);
        } else if (!GetFullPathNameA(norm_spec, sizeof(full), full, NULL)) {
            CopyString(full, sizeof(full), norm_spec);
        }
        if (!field[0]) {
            CopyString(result, capacity, full);
            return true;
        }
        if (_stricmp(field, "WINDOWS") == 0) {
            char tmp[MAX_PATH];
            if (_strnicmp(values[0], "/mnt/", 5) == 0 && isalpha((unsigned char)values[0][5]) &&
                (values[0][6] == '/' || values[0][6] == '\0')) {
                snprintf(tmp, sizeof(tmp), "%c:%s", (char)toupper((unsigned char)values[0][5]),
                    values[0][6] ? values[0] + 6 : "\\");
                for (char *q = tmp; *q; ++q) if (*q == '/') *q = '\\';
            } else {
                CopyString(tmp, sizeof(tmp), full);
                for (char *q = tmp; *q; ++q) if (*q == '/') *q = '\\';
            }
            CopyString(result, capacity, tmp);
            return true;
        }
        if (_stricmp(field, "UNIX") == 0 || _stricmp(field, "WSL") == 0) {
            bool want_wsl = (_stricmp(field, "WSL") == 0);
            char tmp[MAX_PATH];
            CopyString(tmp, sizeof(tmp), full);
            for (char *q = tmp; *q; ++q) {
                if (*q == '\\') *q = '/';
            }
            if (want_wsl && isalpha((unsigned char)tmp[0]) && tmp[1] == ':') {
                char drv = (char)tolower((unsigned char)tmp[0]);
                const char *rest = (tmp[2] == '/') ? tmp + 2 : tmp + 2;
                snprintf(result, capacity, "/mnt/%c%s", drv, rest);
            } else {
                CopyString(result, capacity, tmp);
            }
            return true;
        }
        if (_stricmp(field, "DEVICE") == 0) {
            if (full[0] == '\\' && full[1] == '\\') {
                const char *s1 = strchr(full + 2, '\\');
                const char *s2 = s1 ? strchr(s1 + 1, '\\') : NULL;
                size_t len = s2 ? (size_t)(s2 - full) : strlen(full);
                if (len >= capacity) len = capacity - 1;
                memcpy(result, full, len);
                result[len] = '\0';
            } else if (full[0] && full[1] == ':') {
                snprintf(result, capacity, "%c:", full[0]);
            } else {
                CopyString(result, capacity, "");
            }
            return true;
        }
        if (_stricmp(field, "DIRECTORY") == 0) {
            char *last_slash = strrchr(full, '\\');
            if (last_slash) {
                size_t len = (size_t)(last_slash - full + 1);
                if (len >= capacity) len = capacity - 1;
                memcpy(result, full, len);
                result[len] = '\0';
            } else {
                CopyString(result, capacity, "");
            }
            return true;
        }
        if (_stricmp(field, "NAME") == 0) {
            char *last_slash = strrchr(full, '\\');
            const char *name_part = last_slash ? last_slash + 1 : full;
            char *dot = strrchr(name_part, '.');
            size_t len = dot ? (size_t)(dot - name_part) : strlen(name_part);
            if (len >= capacity) len = capacity - 1;
            memcpy(result, name_part, len);
            result[len] = '\0';
            return true;
        }
        if (_stricmp(field, "TYPE") == 0) {
            char *dot = strrchr(full, '.');
            CopyString(result, capacity, dot ? dot : "");
            return true;
        }
        CopyString(result, capacity, full);
        return true;
    }
    if (function == LEXICAL_TRNLNM && argument_count >= 1) {
        const char *logname = values[0];
        for (int i = 0; i < ctx->logical_count; ++i) {
            if (_stricmp(logname, ctx->logical_table[i].logical) == 0) {
                CopyString(result, capacity, ctx->logical_table[i].equivalence);
                return true;
            }
        }
        char env[WCL_MAX_INPUT];
        DWORD elen = GetEnvironmentVariableA(logname, env, sizeof(env));
        if (elen > 0 && elen < sizeof(env)) {
            CopyString(result, capacity, env);
            return true;
        }
        CopyString(result, capacity, "");
        return true;
    }
    if (function == LEXICAL_PRIVILEGE && argument_count >= 1) {
        const char *priv = values[0];
        if (_stricmp(priv, "ELEVATED") == 0 || _stricmp(priv, "ADMIN") == 0 ||
            _stricmp(priv, "SETPRV") == 0 || _stricmp(priv, "SYSPRV") == 0) {
            BOOL is_admin = FALSE;
            PSID admin_group = NULL;
            SID_IDENTIFIER_AUTHORITY nt_auth = SECURITY_NT_AUTHORITY;
            if (AllocateAndInitializeSid(&nt_auth, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admin_group)) {
                CheckTokenMembership(NULL, admin_group, &is_admin);
                FreeSid(admin_group);
            }
            CopyString(result, capacity, is_admin ? "TRUE" : "FALSE");
            return true;
        }
        HANDLE hToken = NULL;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken)) {
            LUID luid;
            char priv_name[128];
            snprintf(priv_name, sizeof(priv_name), "%s", priv);
            if (_stricmp(priv, "DEBUG") == 0) CopyString(priv_name, sizeof(priv_name), SE_DEBUG_NAME);
            else if (_stricmp(priv, "SHUTDOWN") == 0) CopyString(priv_name, sizeof(priv_name), SE_SHUTDOWN_NAME);
            else if (_stricmp(priv, "BACKUP") == 0) CopyString(priv_name, sizeof(priv_name), SE_BACKUP_NAME);
            else if (_stricmp(priv, "RESTORE") == 0) CopyString(priv_name, sizeof(priv_name), SE_RESTORE_NAME);
            else if (_stricmp(priv, "SECURITY") == 0) CopyString(priv_name, sizeof(priv_name), SE_SECURITY_NAME);

            if (LookupPrivilegeValueA(NULL, priv_name, &luid)) {
                PRIVILEGE_SET privs = {0};
                privs.PrivilegeCount = 1;
                privs.Control = PRIVILEGE_SET_ALL_NECESSARY;
                privs.Privilege[0].Luid = luid;
                BOOL result_priv = FALSE;
                PrivilegeCheck(hToken, &privs, &result_priv);
                CloseHandle(hToken);
                CopyString(result, capacity, result_priv ? "TRUE" : "FALSE");
                return true;
            }
            CloseHandle(hToken);
        }
        CopyString(result, capacity, "FALSE");
        return true;
    }
    if (function == LEXICAL_REGISTRY && argument_count >= 1) {
        const char *full_key = values[0];
        const char *val_name = (argument_count >= 2) ? values[1] : "";
        const char *def_val = (argument_count >= 3) ? values[2] : "";

        HKEY hRoot = HKEY_CURRENT_USER;
        const char *subkey = full_key;
        if (_strnicmp(full_key, "HKLM\\", 5) == 0) { hRoot = HKEY_LOCAL_MACHINE; subkey = full_key + 5; }
        else if (_strnicmp(full_key, "HKEY_LOCAL_MACHINE\\", 19) == 0) { hRoot = HKEY_LOCAL_MACHINE; subkey = full_key + 19; }
        else if (_strnicmp(full_key, "HKCU\\", 5) == 0) { hRoot = HKEY_CURRENT_USER; subkey = full_key + 5; }
        else if (_strnicmp(full_key, "HKEY_CURRENT_USER\\", 18) == 0) { hRoot = HKEY_CURRENT_USER; subkey = full_key + 18; }
        else if (_strnicmp(full_key, "HKCR\\", 5) == 0) { hRoot = HKEY_CLASSES_ROOT; subkey = full_key + 5; }
        else if (_strnicmp(full_key, "HKEY_CLASSES_ROOT\\", 18) == 0) { hRoot = HKEY_CLASSES_ROOT; subkey = full_key + 18; }
        else if (_strnicmp(full_key, "HKU\\", 4) == 0) { hRoot = HKEY_USERS; subkey = full_key + 4; }
        else if (_strnicmp(full_key, "HKEY_USERS\\", 11) == 0) { hRoot = HKEY_USERS; subkey = full_key + 11; }
        else if (_strnicmp(full_key, "HKCC\\", 5) == 0) { hRoot = HKEY_CURRENT_CONFIG; subkey = full_key + 5; }
        else if (_strnicmp(full_key, "HKEY_CURRENT_CONFIG\\", 20) == 0) { hRoot = HKEY_CURRENT_CONFIG; subkey = full_key + 20; }

        HKEY hKey = NULL;
        if (RegOpenKeyExA(hRoot, subkey, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            DWORD type = 0;
            BYTE data[4096];
            DWORD size = sizeof(data) - 1;
            LONG qres = RegQueryValueExA(hKey, val_name, NULL, &type, data, &size);
            RegCloseKey(hKey);
            if (qres == ERROR_SUCCESS) {
                if (type == REG_SZ || type == REG_EXPAND_SZ) {
                    data[size] = '\0';
                    CopyString(result, capacity, (const char*)data);
                    return true;
                } else if (type == REG_DWORD && size >= sizeof(DWORD)) {
                    DWORD dw = *(DWORD*)data;
                    snprintf(result, capacity, "%lu", (unsigned long)dw);
                    return true;
                } else if (type == REG_QWORD && size >= sizeof(unsigned long long)) {
                    unsigned long long qw = *(unsigned long long*)data;
                    snprintf(result, capacity, "%llu", qw);
                    return true;
                } else if (type == REG_MULTI_SZ) {
                    data[size] = '\0';
                    CopyString(result, capacity, (const char*)data);
                    return true;
                }
            }
        }
        CopyString(result, capacity, def_val);
        return true;
    }
    if (function == LEXICAL_TYPE && argument_count == 1) {
        const char *sym_val = GetSymbol(ctx, values[0]);
        if (!sym_val) {
            CopyString(result, capacity, "");
            return true;
        }
        long long parsed = 0;
        if (ParseLexicalInteger(sym_val, &parsed)) {
            CopyString(result, capacity, "INTEGER");
        } else {
            CopyString(result, capacity, "STRING");
        }
        return true;
    }
    if (function == LEXICAL_USER && argument_count == 0) {
        char user[128] = {0};
        DWORD ulen = sizeof(user);
        char domain[128] = {0};
        DWORD dlen = sizeof(domain);
        if (GetEnvironmentVariableA("USERDOMAIN", domain, dlen) > 0 && GetUserNameA(user, &ulen)) {
            snprintf(result, capacity, "%s\\%s", domain, user);
        } else if (GetUserNameA(user, &ulen)) {
            CopyString(result, capacity, user);
        } else {
            CopyString(result, capacity, "UNKNOWN");
        }
        return true;
    }
    if (function == LEXICAL_PROCESS && argument_count == 0) {
        char path[MAX_PATH] = {0};
        if (GetModuleFileNameA(NULL, path, sizeof(path)) > 0) {
            const char *slash = strrchr(path, '\\');
            CopyString(result, capacity, slash ? slash + 1 : path);
        } else {
            CopyString(result, capacity, "wcl.exe");
        }
        return true;
    }
    if (function == LEXICAL_DIRECTORY && argument_count == 0) {
        char cwd[MAX_PATH] = {0};
        if (GetCurrentDirectoryA(sizeof(cwd), cwd) > 0) {
            CopyString(result, capacity, cwd);
            return true;
        }
        CopyString(result, capacity, ".");
        return true;
    }
    if (function == LEXICAL_MODE && argument_count == 0) {
        DWORD in_mode = 0;
        HANDLE hIn = (ctx && ctx->hConsoleIn != INVALID_HANDLE_VALUE) ? ctx->hConsoleIn : GetStdHandle(STD_INPUT_HANDLE);
        bool interactive = hIn != INVALID_HANDLE_VALUE && GetConsoleMode(hIn, &in_mode);
        CopyString(result, capacity, interactive ? "INTERACTIVE" : "BATCH");
        return true;
    }
    if (function == LEXICAL_MESSAGE && argument_count == 1) {
        long long code_val = 0;
        if (!ParseLexicalInteger(values[0], &code_val)) {
            if (_strnicmp(values[0], "0x", 2) == 0 || _strnicmp(values[0], "%X", 2) == 0) {
                code_val = (long long)strtoul(values[0] + 2, NULL, 16);
            } else {
                return false;
            }
        }
        DWORD code = (DWORD)code_val;
        char msg[512] = {0};
        DWORD len = FormatMessageA(
            FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            NULL, code, 0, msg, sizeof(msg) - 1, NULL);
        if (len > 0) {
            while (len > 0 && (msg[len - 1] == '\r' || msg[len - 1] == '\n' || msg[len - 1] == ' ')) {
                msg[--len] = '\0';
            }
            snprintf(result, capacity, "%%WIN32-%c-%lu, %s",
                code == 0 ? 'S' : 'E', (unsigned long)code, msg);
        } else {
            snprintf(result, capacity, "%%WIN32-I-%lu, Status code 0x%08lX",
                (unsigned long)code, (unsigned long)code);
        }
        return true;
    }
    if (function == LEXICAL_CVTIME && argument_count <= 3) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        const char *months[] = { "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC" };
        const char *weekdays[] = { "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday" };
        const char *input = argument_count >= 1 ? values[0] : "";
        const char *out_fmt = argument_count >= 2 && values[1][0] ? values[1] : "COMPARISON";
        const char *out_field = argument_count >= 3 && values[2][0] ? values[2] : "DATETIME";

        if (input[0]) {
            if (_stricmp(input, "TODAY") == 0) {
                st.wHour = 0; st.wMinute = 0; st.wSecond = 0; st.wMilliseconds = 0;
            } else if (_stricmp(input, "YESTERDAY") == 0) {
                FILETIME ft; ULARGE_INTEGER ui;
                SystemTimeToFileTime(&st, &ft);
                ui.LowPart = ft.dwLowDateTime; ui.HighPart = ft.dwHighDateTime;
                ui.QuadPart -= 86400ULL * 10000000ULL;
                ft.dwLowDateTime = ui.LowPart; ft.dwHighDateTime = ui.HighPart;
                FileTimeToSystemTime(&ft, &st);
                st.wHour = 0; st.wMinute = 0; st.wSecond = 0; st.wMilliseconds = 0;
            } else if (_stricmp(input, "TOMORROW") == 0) {
                FILETIME ft; ULARGE_INTEGER ui;
                SystemTimeToFileTime(&st, &ft);
                ui.LowPart = ft.dwLowDateTime; ui.HighPart = ft.dwHighDateTime;
                ui.QuadPart += 86400ULL * 10000000ULL;
                ft.dwLowDateTime = ui.LowPart; ft.dwHighDateTime = ui.HighPart;
                FileTimeToSystemTime(&ft, &st);
                st.wHour = 0; st.wMinute = 0; st.wSecond = 0; st.wMilliseconds = 0;
            } else {
                int dd = 0, yy = 0, hh = 0, mm = 0, ss = 0, hs = 0;
                char mon[8] = {0};
                if (sscanf_s(input, "%d-%3[A-Za-z]-%d %d:%d:%d.%d", &dd, mon, (unsigned)sizeof(mon), &yy, &hh, &mm, &ss, &hs) >= 3) {
                    st.wDay = (WORD)dd; st.wYear = (WORD)yy;
                    st.wHour = (WORD)hh; st.wMinute = (WORD)mm; st.wSecond = (WORD)ss; st.wMilliseconds = (WORD)(hs * 10);
                    for (int m = 0; m < 12; ++m) {
                        if (_stricmp(mon, months[m]) == 0) { st.wMonth = (WORD)(m + 1); break; }
                    }
                } else {
                    /* Try ISO YYYY-MM-DD[ HH:MM:SS[.hs]] */
                    int mo = 0;
                    if (sscanf_s(input, "%d-%d-%d %d:%d:%d.%d", &yy, &mo, &dd, &hh, &mm, &ss, &hs) >= 3) {
                        st.wYear = (WORD)yy; st.wMonth = (WORD)mo; st.wDay = (WORD)dd;
                        st.wHour = (WORD)hh; st.wMinute = (WORD)mm; st.wSecond = (WORD)ss; st.wMilliseconds = (WORD)(hs * 10);
                    }
                }
            }
        }

        if (_stricmp(out_field, "YEAR") == 0) {
            snprintf(result, capacity, "%04d", st.wYear);
        } else if (_stricmp(out_field, "MONTH") == 0) {
            snprintf(result, capacity, "%02d", st.wMonth);
        } else if (_stricmp(out_field, "DAY") == 0) {
            snprintf(result, capacity, "%02d", st.wDay);
        } else if (_stricmp(out_field, "HOUR") == 0) {
            snprintf(result, capacity, "%02d", st.wHour);
        } else if (_stricmp(out_field, "MINUTE") == 0) {
            snprintf(result, capacity, "%02d", st.wMinute);
        } else if (_stricmp(out_field, "SECOND") == 0) {
            snprintf(result, capacity, "%02d", st.wSecond);
        } else if (_stricmp(out_field, "HUNDREDTH") == 0) {
            snprintf(result, capacity, "%02d", st.wMilliseconds / 10);
        } else if (_stricmp(out_field, "WEEKDAY") == 0) {
            CopyString(result, capacity, weekdays[st.wDayOfWeek % 7]);
        } else if (_stricmp(out_field, "DATE") == 0) {
            if (_stricmp(out_fmt, "ABSOLUTE") == 0) {
                snprintf(result, capacity, "%02d-%s-%04d", st.wDay, months[st.wMonth - 1], st.wYear);
            } else {
                snprintf(result, capacity, "%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
            }
        } else if (_stricmp(out_field, "TIME") == 0) {
            snprintf(result, capacity, "%02d:%02d:%02d.%02d", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds / 10);
        } else {
            if (_stricmp(out_fmt, "ABSOLUTE") == 0) {
                snprintf(result, capacity, "%02d-%s-%04d %02d:%02d:%02d.%02d",
                    st.wDay, months[st.wMonth - 1], st.wYear, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds / 10);
            } else {
                snprintf(result, capacity, "%04d-%02d-%02d %02d:%02d:%02d.%02d",
                    st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds / 10);
            }
        }
        return true;
    }
    if (function == LEXICAL_UNIQUE && argument_count == 0) {
        typedef HRESULT (WINAPI *PFN_CoCreateGuid)(GUID*);
        HMODULE hOle = LoadLibraryA("ole32.dll");
        PFN_CoCreateGuid pfn = hOle ? (PFN_CoCreateGuid)GetProcAddress(hOle, "CoCreateGuid") : NULL;
        GUID guid;
        memset(&guid, 0, sizeof(guid));
        HRESULT hr = pfn ? pfn(&guid) : E_FAIL;
        if (hOle) FreeLibrary(hOle);
        if (SUCCEEDED(hr)) {
            snprintf(result, capacity, "%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                (unsigned long)guid.Data1, guid.Data2, guid.Data3,
                guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3],
                guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);
            return true;
        }
        /* Fallback using high-res timer + PID */
        LARGE_INTEGER pc; QueryPerformanceCounter(&pc);
        snprintf(result, capacity, "%08lX-%04X-%04X-%04X-%012llX",
            (unsigned long)GetCurrentProcessId(),
            (unsigned int)(GetTickCount64() & 0xFFFF),
            (unsigned int)((pc.QuadPart >> 16) & 0xFFFF),
            (unsigned int)(pc.QuadPart & 0xFFFF),
            (unsigned long long)(pc.QuadPart ^ ((unsigned long long)GetTickCount64() << 20)));
        return true;
    }
    if ((function == LEXICAL_CVUI || function == LEXICAL_CVSI) && argument_count == 3) {
        long long bit_pos = 0, bit_cnt = 0;
        if (!ParseLexicalInteger(values[0], &bit_pos) || !ParseLexicalInteger(values[1], &bit_cnt)) return false;
        if (bit_pos < 0 || bit_cnt <= 0 || bit_cnt > 32) return false;
        const unsigned char *bytes = (const unsigned char*)values[2];
        size_t blen = strlen(values[2]);
        unsigned long long val = 0;
        for (long long b = 0; b < bit_cnt; ++b) {
            size_t idx = (size_t)((bit_pos + b) / 8);
            int bit = (int)((bit_pos + b) % 8);
            if (idx < blen && (bytes[idx] & (1u << bit))) {
                val |= (1ULL << b);
            }
        }
        if (function == LEXICAL_CVSI && bit_cnt < 64 && (val & (1ULL << (bit_cnt - 1)))) {
            long long sval = (long long)(val | (~0ULL << bit_cnt));
            snprintf(result, capacity, "%lld", sval);
        } else {
            snprintf(result, capacity, "%llu", val);
        }
        return true;
    }
    if (function == LEXICAL_FAO && argument_count >= 1) {
        const char *fmt = values[0];
        size_t pos = 0;
        int arg_idx = 1;
        for (const char *p = fmt; *p && pos + 1 < capacity; ) {
            if (*p != '!') {
                result[pos++] = *p++;
                continue;
            }
            p++;
            if (*p == '!') {
                result[pos++] = '!';
                p++;
                continue;
            }
            if (*p == '/') {
                result[pos++] = '\n';
                p++;
                continue;
            }
            if (*p == '_') {
                result[pos++] = '\t';
                p++;
                continue;
            }
            if (*p == '%' && (p[1] == 'T' || p[1] == 't' || p[1] == 'D' || p[1] == 'd')) {
                SYSTEMTIME st; GetLocalTime(&st);
                const char *months[] = { "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC" };
                char tmp[64];
                if (p[1] == 'T' || p[1] == 't') {
                    snprintf(tmp, sizeof(tmp), "%02d:%02d:%02d.%02d", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds / 10);
                } else {
                    snprintf(tmp, sizeof(tmp), "%02d-%s-%04d %02d:%02d:%02d.%02d",
                        st.wDay, months[st.wMonth - 1], st.wYear, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds / 10);
                }
                for (size_t k = 0; tmp[k] && pos + 1 < capacity; ++k) result[pos++] = tmp[k];
                p += 2;
                continue;
            }
            int width = 0;
            while (isdigit((unsigned char)*p)) {
                width = width * 10 + (*p - '0');
                p++;
            }
            char tmp[WCL_MAX_INPUT] = {0};
            if ((p[0] == 'A' || p[0] == 'a') && (p[1] == 'S' || p[1] == 's')) {
                const char *s = (arg_idx < argument_count) ? values[arg_idx++] : "";
                if (width > 0) snprintf(tmp, sizeof(tmp), "%-*.*s", width, width, s);
                else CopyString(tmp, sizeof(tmp), s);
                p += 2;
            } else if ((p[0] == 'U' || p[0] == 'u') && (p[1] == 'L' || p[1] == 'l')) {
                long long v = 0;
                if (arg_idx < argument_count) ParseLexicalInteger(values[arg_idx++], &v);
                if (width > 0) snprintf(tmp, sizeof(tmp), "%*llu", width, (unsigned long long)(unsigned long)v);
                else snprintf(tmp, sizeof(tmp), "%llu", (unsigned long long)(unsigned long)v);
                p += 2;
            } else if ((p[0] == 'S' || p[0] == 's') && (p[1] == 'L' || p[1] == 'l')) {
                long long v = 0;
                if (arg_idx < argument_count) ParseLexicalInteger(values[arg_idx++], &v);
                if (width > 0) snprintf(tmp, sizeof(tmp), "%*lld", width, v);
                else snprintf(tmp, sizeof(tmp), "%lld", v);
                p += 2;
            } else if ((p[0] == 'X' || p[0] == 'x') && (p[1] == 'L' || p[1] == 'l')) {
                long long v = 0;
                if (arg_idx < argument_count) ParseLexicalInteger(values[arg_idx++], &v);
                if (width > 0) snprintf(tmp, sizeof(tmp), "%0*lX", width, (unsigned long)v);
                else snprintf(tmp, sizeof(tmp), "%lX", (unsigned long)v);
                p += 2;
            } else if ((p[0] == 'Z' || p[0] == 'z') && (p[1] == 'L' || p[1] == 'l')) {
                long long v = 0;
                if (arg_idx < argument_count) ParseLexicalInteger(values[arg_idx++], &v);
                if (width > 0) snprintf(tmp, sizeof(tmp), "%0*llu", width, (unsigned long long)(unsigned long)v);
                else snprintf(tmp, sizeof(tmp), "%llu", (unsigned long long)(unsigned long)v);
                p += 2;
            } else if ((p[0] == 'A' || p[0] == 'a') && (p[1] == 'D' || p[1] == 'd')) {
                long long n = 0;
                if (arg_idx < argument_count) ParseLexicalInteger(values[arg_idx++], &n);
                const char *s = (arg_idx < argument_count) ? values[arg_idx++] : "";
                if (n < 0) n = 0;
                snprintf(tmp, sizeof(tmp), "%.*s", (int)n, s);
                p += 2;
            } else if (p[0] == 'S' || p[0] == 's') {
                CopyString(tmp, sizeof(tmp), "s");
                p++;
            } else {
                if (*p) p++;
            }
            for (size_t k = 0; tmp[k] && pos + 1 < capacity; ++k) result[pos++] = tmp[k];
        }
        result[pos] = '\0';
        return true;
    }
    if (function == LEXICAL_GETQUI && argument_count >= 1) {
        const char *item = values[0];
        if (_stricmp(item, "DEFAULT_PRINTER") == 0 || _stricmp(item, "QUEUE_NAME") == 0) {
            char printer[MAX_PATH] = {0};
            DWORD plen = sizeof(printer);
            if (GetDefaultPrinterA(printer, &plen)) CopyString(result, capacity, printer);
            else CopyString(result, capacity, "NONE");
            return true;
        }
        if (_stricmp(item, "PRINTER_COUNT") == 0) {
            DWORD needed = 0, returned = 0;
            EnumPrintersA(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 1, NULL, 0, &needed, &returned);
            if (needed > 0) {
                BYTE *buf = (BYTE*)malloc(needed);
                if (buf) {
                    EnumPrintersA(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 1, buf, needed, &needed, &returned);
                    free(buf);
                }
            }
            snprintf(result, capacity, "%lu", (unsigned long)returned);
            return true;
        }
        if (_stricmp(item, "JOB_COUNT") == 0 || _stricmp(item, "BATCH_COUNT") == 0) {
            int active_jobs = 0;
            for (int i = 0; i < ctx->background_job_count; ++i) {
                if (ctx->background_jobs[i].active) active_jobs++;
            }
            snprintf(result, capacity, "%d", active_jobs);
            return true;
        }
        if (_stricmp(item, "TASK_COUNT") == 0 || _stricmp(item, "ENTRY_COUNT") == 0) {
            int count = 0;
            char schtasks_path[MAX_PATH];
            schtasks_path[0] = '\0';
            UINT sys_len = GetSystemDirectoryA(schtasks_path, MAX_PATH);
            const char *app_path = NULL;
            if (sys_len > 0 && sys_len < MAX_PATH - 16) {
                snprintf(schtasks_path + sys_len, sizeof(schtasks_path) - sys_len, "\\schtasks.exe");
                app_path = schtasks_path;
            }
            size_t cap = 65536;
            char *captured = (char *)malloc(cap);
            if (captured) {
                DWORD exit_code = 1;
                if (WclRunCapture(app_path, "schtasks.exe /query /fo csv /nh", false, captured, cap, &exit_code)) {
                    char *line_ctx = NULL;
                    for (char *line = strtok_s(captured, "\r\n", &line_ctx); line; line = strtok_s(NULL, "\r\n", &line_ctx)) {
                        if (strstr(line, "WCL_")) count++;
                    }
                }
                free(captured);
            }
            snprintf(result, capacity, "%d", count);
            return true;
        }
        if (_stricmp(item, "JOB_STATUS") == 0 || _stricmp(item, "ENTRY_STATUS") == 0) {
            int target_id = argument_count >= 2 ? atoi(values[1]) : 0;
            const char *st = "NOT_FOUND";
            for (int i = 0; i < ctx->background_job_count; ++i) {
                if (target_id == 0 || ctx->background_jobs[i].entry_id == target_id) {
                    if (ctx->background_jobs[i].active) {
                        DWORD code = STILL_ACTIVE;
                        if (ctx->background_jobs[i].hProcess && GetExitCodeProcess(ctx->background_jobs[i].hProcess, &code)) {
                            st = (code == STILL_ACTIVE) ? "EXECUTING" : "COMPLETED";
                        } else {
                            st = "EXECUTING";
                        }
                    } else {
                        st = "COMPLETED";
                    }
                    break;
                }
            }
            CopyString(result, capacity, st);
            return true;
        }
        return false;
    }
    if (function == LEXICAL_CLOUD && argument_count == 1) {
        const char *item = values[0];
        char buf[MAX_PATH] = {0};
        if (_stricmp(item, "AWS_REGION") == 0) {
            if (GetEnvironmentVariableA("AWS_DEFAULT_REGION", buf, sizeof(buf)) > 0 ||
                GetEnvironmentVariableA("AWS_REGION", buf, sizeof(buf)) > 0) {
                CopyString(result, capacity, buf);
            } else CopyString(result, capacity, "");
            return true;
        }
        if (_stricmp(item, "AWS_PROFILE") == 0) {
            if (GetEnvironmentVariableA("AWS_PROFILE", buf, sizeof(buf)) > 0) CopyString(result, capacity, buf);
            else CopyString(result, capacity, "default");
            return true;
        }
        if (_stricmp(item, "AZURE_SUB") == 0 || _stricmp(item, "AZURE_SUBSCRIPTION") == 0) {
            if (GetEnvironmentVariableA("AZURE_SUBSCRIPTION_ID", buf, sizeof(buf)) > 0) CopyString(result, capacity, buf);
            else CopyString(result, capacity, "");
            return true;
        }
        if (_stricmp(item, "KUBE_CONTEXT") == 0) {
            if (GetEnvironmentVariableA("KUBE_CONTEXT", buf, sizeof(buf)) > 0) CopyString(result, capacity, buf);
            else CopyString(result, capacity, "");
            return true;
        }
        if (_stricmp(item, "KUBE_NAMESPACE") == 0) {
            if (GetEnvironmentVariableA("KUBE_NAMESPACE", buf, sizeof(buf)) > 0) CopyString(result, capacity, buf);
            else CopyString(result, capacity, "default");
            return true;
        }
        if (_stricmp(item, "CONTAINER_ENGINE") == 0) {
            if (SearchPathA(NULL, "docker.exe", NULL, sizeof(buf), buf, NULL) > 0) CopyString(result, capacity, "DOCKER");
            else if (SearchPathA(NULL, "podman.exe", NULL, sizeof(buf), buf, NULL) > 0) CopyString(result, capacity, "PODMAN");
            else CopyString(result, capacity, "NONE");
            return true;
        }
        if (_stricmp(item, "WSL_AVAILABLE") == 0) {
            bool ok = SearchPathA(NULL, "wsl.exe", NULL, sizeof(buf), buf, NULL) > 0;
            CopyString(result, capacity, ok ? "TRUE" : "FALSE");
            return true;
        }
        return false;
    }
    if (function == LEXICAL_JSON && argument_count == 2) {
        /* Lightweight dot-path JSON extractor: F$JSON(json_text, "a.b.0.c") */
        const char *jp = values[0];
        const char *path = values[1];
        if (!jp || !path) return false;
        while (*jp && isspace((unsigned char)*jp)) jp++;

        char path_buf[WCL_MAX_INPUT];
        CopyString(path_buf, sizeof(path_buf), path);
        char *seg = path_buf;
        while (*seg) {
            while (*seg == '.') seg++;
            if (!*seg) break;
            char *dot = strchr(seg, '.');
            if (dot) *dot = '\0';

            while (*jp && isspace((unsigned char)*jp)) jp++;
            if (*jp == '{') {
                jp++;
                bool found_key = false;
                while (*jp) {
                    while (*jp && (isspace((unsigned char)*jp) || *jp == ',')) jp++;
                    if (*jp == '}' || !*jp) break;
                    if (*jp != '"') return false;
                    jp++;
                    char key[128]; size_t klen = 0;
                    while (*jp && *jp != '"' && klen + 1 < sizeof(key)) {
                        if (*jp == '\\' && jp[1]) jp++;
                        key[klen++] = *jp++;
                    }
                    key[klen] = '\0';
                    if (*jp == '"') jp++;
                    while (*jp && (isspace((unsigned char)*jp) || *jp == ':')) jp++;
                    if (strcmp(key, seg) == 0) { found_key = true; break; }
                    /* Skip value */
                    int depth = 0; bool inq = false;
                    while (*jp) {
                        if (*jp == '"' && (jp[-1] != '\\')) inq = !inq;
                        else if (!inq) {
                            if (*jp == '{' || *jp == '[') depth++;
                            else if (*jp == '}' || *jp == ']') {
                                if (depth == 0) break;
                                depth--;
                            } else if (*jp == ',' && depth == 0) break;
                        }
                        jp++;
                    }
                }
                if (!found_key) { CopyString(result, capacity, ""); return true; }
            } else if (*jp == '[') {
                int target_idx = atoi(seg);
                jp++;
                int cur_idx = 0;
                bool found_elem = false;
                while (*jp) {
                    while (*jp && (isspace((unsigned char)*jp) || *jp == ',')) jp++;
                    if (*jp == ']' || !*jp) break;
                    if (cur_idx == target_idx) { found_elem = true; break; }
                    int depth = 0; bool inq = false;
                    while (*jp) {
                        if (*jp == '"' && (jp[-1] != '\\')) inq = !inq;
                        else if (!inq) {
                            if (*jp == '{' || *jp == '[') depth++;
                            else if (*jp == '}' || *jp == ']') {
                                if (depth == 0) break;
                                depth--;
                            } else if (*jp == ',' && depth == 0) break;
                        }
                        jp++;
                    }
                    cur_idx++;
                }
                if (!found_elem) { CopyString(result, capacity, ""); return true; }
            } else {
                CopyString(result, capacity, "");
                return true;
            }
            seg = dot ? dot + 1 : seg + strlen(seg);
        }

        while (*jp && isspace((unsigned char)*jp)) jp++;
        if (*jp == '"') {
            jp++;
            size_t rlen = 0;
            while (*jp && *jp != '"' && rlen + 1 < capacity) {
                if (*jp == '\\' && jp[1]) jp++;
                result[rlen++] = *jp++;
            }
            result[rlen] = '\0';
            return true;
        }
        size_t rlen = 0;
        int depth = 0; bool inq = false;
        while (*jp && rlen + 1 < capacity) {
            if (*jp == '"' && jp[-1] != '\\') inq = !inq;
            else if (!inq) {
                if (*jp == '{' || *jp == '[') depth++;
                else if (*jp == '}' || *jp == ']') {
                    if (depth == 0) break;
                    depth--;
                } else if ((*jp == ',' || isspace((unsigned char)*jp)) && depth == 0) break;
            }
            result[rlen++] = *jp++;
        }
        result[rlen] = '\0';
        return true;
    }
    if (function == LEXICAL_MATCH_WILD && argument_count == 2) {
        CopyString(result, capacity, MatchesWildcard(values[1], values[0]) ? "TRUE" : "FALSE");
        return true;
    }
    if (function == LEXICAL_EXISTS && argument_count == 1) {
        DWORD attr = GetFileAttributesA(values[0]);
        CopyString(result, capacity, (attr != INVALID_FILE_ATTRIBUTES) ? "TRUE" : "FALSE");
        return true;
    }
    if (function == LEXICAL_DEVICE && (argument_count == 0 || argument_count == 1)) {
        const char *filter = (argument_count == 1) ? values[0] : "";
        char drives[512];
        DWORD len = GetLogicalDriveStringsA(sizeof(drives), drives);
        result[0] = '\0';
        if (len && len < sizeof(drives)) {
            for (char *d = drives; *d; d += strlen(d) + 1) {
                UINT t = GetDriveTypeA(d);
                if (filter[0]) {
                    if (_stricmp(filter, "FIXED") == 0 && t != DRIVE_FIXED) continue;
                    if (_stricmp(filter, "REMOTE") == 0 && t != DRIVE_REMOTE) continue;
                    if (_stricmp(filter, "REMOVABLE") == 0 && t != DRIVE_REMOVABLE) continue;
                    if (_stricmp(filter, "CDROM") == 0 && t != DRIVE_CDROM) continue;
                }
                if (result[0]) AppendString(result, capacity, ",");
                AppendString(result, capacity, d);
            }
        }
        return true;
    }
    if (function == LEXICAL_PID && (argument_count == 0 || argument_count == 1)) {
        const char *arg = (argument_count == 1) ? values[0] : "1";
        bool want_count = (_stricmp(arg, "COUNT") == 0);
        int target_idx = want_count ? 0 : atoi(arg);
        if (!want_count && target_idx < 1) target_idx = 1;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) { CopyString(result, capacity, ""); return true; }
        PROCESSENTRY32 pe;
        pe.dwSize = sizeof(pe);
        int count = 0;
        DWORD found_pid = 0;
        if (Process32First(snap, &pe)) {
            do {
                count++;
                if (!want_count && count == target_idx) { found_pid = pe.th32ProcessID; break; }
            } while (Process32Next(snap, &pe));
        }
        CloseHandle(snap);
        if (want_count) snprintf(result, capacity, "%d", count);
        else if (found_pid) snprintf(result, capacity, "%lu", (unsigned long)found_pid);
        else CopyString(result, capacity, "");
        return true;
    }
    if (function == LEXICAL_DELTA_TIME && argument_count == 2) {
        int y1 = 0, mo1 = 0, d1 = 0, h1 = 0, m1 = 0, s1 = 0;
        int y2 = 0, mo2 = 0, d2 = 0, h2 = 0, m2 = 0, s2 = 0;
        long long t1 = 0, t2 = 0;
        bool ok1 = false, ok2 = false;
        if (sscanf_s(values[0], "%d-%d-%d%*c%d:%d:%d", &y1, &mo1, &d1, &h1, &m1, &s1) == 6) {
            t1 = (long long)h1 * 3600 + m1 * 60 + s1 + (long long)d1 * 86400;
            ok1 = true;
        } else if (sscanf_s(values[0], "%d:%d:%d", &h1, &m1, &s1) == 3) {
            t1 = (long long)h1 * 3600 + m1 * 60 + s1;
            ok1 = true;
        }
        if (sscanf_s(values[1], "%d-%d-%d%*c%d:%d:%d", &y2, &mo2, &d2, &h2, &m2, &s2) == 6) {
            t2 = (long long)h2 * 3600 + m2 * 60 + s2 + (long long)d2 * 86400;
            ok2 = true;
        } else if (sscanf_s(values[1], "%d:%d:%d", &h2, &m2, &s2) == 3) {
            t2 = (long long)h2 * 3600 + m2 * 60 + s2;
            ok2 = true;
        }
        if (!ok1 || !ok2) return false;
        long long diff = t2 - t1;
        bool neg = diff < 0;
        if (neg) diff = -diff;
        snprintf(result, capacity, "%s%02lld:%02lld:%02lld",
            neg ? "-" : "", diff / 3600, (diff % 3600) / 60, diff % 60);
        return true;
    }
    if (function == LEXICAL_CLIPBOARD && argument_count == 0) {
        result[0] = '\0';
        if (OpenClipboard(NULL)) {
            HANDLE hData = GetClipboardData(CF_TEXT);
            if (hData) {
                const char *txt = (const char*)GlobalLock(hData);
                if (txt) {
                    CopyString(result, capacity, txt);
                    GlobalUnlock(hData);
                }
            }
            CloseClipboard();
        }
        return true;
    }
    if (function == LEXICAL_REPLACE && argument_count == 3) {
        const char *str = values[0], *old_s = values[1], *new_s = values[2];
        size_t olen = strlen(old_s), nlen = strlen(new_s), w = 0;
        if (olen == 0) { CopyString(result, capacity, str); return true; }
        const char *p = str;
        while (*p) {
            const char *hit = strstr(p, old_s);
            if (!hit) {
                size_t rem = strlen(p);
                if (w + rem >= capacity) rem = capacity - w - 1;
                memcpy(result + w, p, rem);
                w += rem;
                break;
            }
            size_t pref = (size_t)(hit - p);
            if (w + pref >= capacity) pref = capacity - w - 1;
            memcpy(result + w, p, pref);
            w += pref;
            size_t cp = nlen;
            if (w + cp >= capacity) cp = capacity - w - 1;
            memcpy(result + w, new_s, cp);
            w += cp;
            p = hit + olen;
        }
        result[w] = '\0';
        return true;
    }
    if (function == LEXICAL_TRIM && argument_count == 1) {
        char str[WCL_MAX_INPUT];
        CopyString(str, sizeof(str), values[0]);
        char *s = str;
        while (*s && isspace((unsigned char)*s)) s++;
        size_t len = strlen(s);
        while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
        CopyString(result, capacity, s);
        return true;
    }
    if (function == LEXICAL_SPLIT_COUNT && argument_count == 2) {
        const char *delim = values[0], *str = values[1];
        size_t dlen = strlen(delim);
        long long count = 0;
        if (str[0] != '\0') {
            count = 1;
            if (dlen > 0) {
                const char *p = str;
                while ((p = strstr(p, delim)) != NULL) { count++; p += dlen; }
            }
        }
        snprintf(result, capacity, "%lld", count);
        return true;
    }
    if (function == LEXICAL_REGEX_MATCH && argument_count == 2) {
        size_t ms = 0, ml = 0;
        CopyString(result, capacity, LexRegexFind(values[0], 0, values[1], &ms, &ml) ? "TRUE" : "FALSE");
        return true;
    }
    if (function == LEXICAL_REGEX_REPLACE && argument_count == 3) {
        const char *str = values[0], *pat = values[1], *repl = values[2];
        size_t slen = strlen(str), rlen = strlen(repl), off = 0, w = 0;
        size_t ms = 0, ml = 0;
        while (off <= slen && LexRegexFind(str, off, pat, &ms, &ml)) {
            if (ms > off) {
                size_t pref = ms - off;
                if (w + pref >= capacity) pref = capacity - w - 1;
                memcpy(result + w, str + off, pref);
                w += pref;
            }
            size_t cp = rlen;
            if (w + cp >= capacity) cp = capacity - w - 1;
            memcpy(result + w, repl, cp);
            w += cp;
            if (ml == 0) {
                if (ms < slen && w + 1 < capacity) result[w++] = str[ms];
                off = ms + 1;
            } else {
                off = ms + ml;
            }
            if (w + 1 >= capacity) break;
        }
        if (off < slen && w + 1 < capacity) {
            size_t rem = slen - off;
            if (w + rem >= capacity) rem = capacity - w - 1;
            memcpy(result + w, str + off, rem);
            w += rem;
        }
        result[w] = '\0';
        return true;
    }
    if (function == LEXICAL_CSV && argument_count == 2) {
        const char *line = values[0];
        long long idx = 0;
        if (!ParseLexicalInteger(values[1], &idx) || idx < 0) return false;
        const char *p = line;
        long long cur = 0;
        result[0] = '\0';
        for (;;) {
            size_t w = 0;
            bool quoted = (*p == '"');
            if (quoted) p++;
            while (*p) {
                if (quoted) {
                    if (*p == '"') {
                        if (p[1] == '"') {
                            if (cur == idx && w + 1 < capacity) result[w++] = '"';
                            p += 2;
                            continue;
                        }
                        p++;
                        break;
                    }
                } else if (*p == ',') {
                    break;
                }
                if (cur == idx && w + 1 < capacity) result[w++] = *p;
                p++;
            }
            if (cur == idx) { result[w] = '\0'; return true; }
            while (*p && *p != ',') p++;
            if (*p != ',') { result[0] = '\0'; return true; }
            p++;
            cur++;
        }
    }
    if (function == LEXICAL_HASH && (argument_count == 1 || argument_count == 2)) {
        char path[MAX_PATH];
        const char *alg = (argument_count == 2) ? values[1] : "SHA256";
        if (!ResolveFileSpecification(ctx, values[0], false, path, sizeof(path))) return false;
        if (!LexHashFile(path, alg, result, capacity)) { result[0] = '\0'; }
        return true;
    }
    if (function == LEXICAL_READ_LINE && argument_count == 2) {
        char path[MAX_PATH];
        long long target_line = 0;
        if (!ParseLexicalInteger(values[1], &target_line) || target_line < 1) return false;
        result[0] = '\0';
        if (!ResolveFileSpecification(ctx, values[0], false, path, sizeof(path))) return true;
        FILE *f = NULL;
        if (fopen_s(&f, path, "r") == 0 && f) {
            char buf[WCL_MAX_INPUT];
            long long ln = 0;
            while (fgets(buf, sizeof(buf), f)) {
                ln++;
                if (ln == target_line) {
                    size_t len = strlen(buf);
                    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) buf[--len] = '\0';
                    CopyString(result, capacity, buf);
                    break;
                }
            }
            fclose(f);
        }
        return true;
    }
    if (function == LEXICAL_LINE_COUNT && argument_count == 1) {
        char path[MAX_PATH];
        if (!ResolveFileSpecification(ctx, values[0], false, path, sizeof(path))) {
            CopyString(result, capacity, "0");
            return true;
        }
        FILE *f = NULL;
        long long lines = 0;
        if (fopen_s(&f, path, "rb") == 0 && f) {
            char buf[4096];
            size_t n;
            while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
                for (size_t i = 0; i < n; ++i) {
                    if (buf[i] == '\n') lines++;
                }
            }
            fclose(f);
        }
        snprintf(result, capacity, "%lld", lines);
        return true;
    }
    if (function == LEXICAL_REALPATH && argument_count == 1) {
        char resolved[MAX_PATH], full[MAX_PATH];
        if (!ResolveFileSpecification(ctx, values[0], true, resolved, sizeof(resolved))) {
            CopyString(resolved, sizeof(resolved), values[0]);
        }
        if (GetFullPathNameA(resolved, (DWORD)sizeof(full), full, NULL) > 0) {
            CopyString(result, capacity, full);
        } else {
            CopyString(result, capacity, resolved);
        }
        return true;
    }
    if (function == LEXICAL_FILE_SIZE && argument_count == 1) {
        char path[MAX_PATH];
        if (!ResolveFileSpecification(ctx, values[0], false, path, sizeof(path))) {
            CopyString(result, capacity, "0");
            return true;
        }
        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (GetFileAttributesExA(path, GetFileExInfoStandard, &fad)) {
            ULONGLONG sz = (((ULONGLONG)fad.nFileSizeHigh) << 32) | (ULONGLONG)fad.nFileSizeLow;
            snprintf(result, capacity, "%llu", (unsigned long long)sz);
        } else {
            CopyString(result, capacity, "-1");
        }
        return true;
    }
    if (function == LEXICAL_TEMP && argument_count == 0) {
        char tp[MAX_PATH] = "";
        GetTempPathA((DWORD)sizeof(tp), tp);
        CopyString(result, capacity, tp);
        return true;
    }
    if (function == LEXICAL_BASE64 && (argument_count == 1 || argument_count == 2)) {
        const char *str = values[0];
        const char *mode = (argument_count == 2) ? values[1] : "ENCODE";
        if (_stricmp(mode, "DECODE") == 0) {
            if (!LexBase64Decode(str, result, capacity)) { result[0] = '\0'; }
        } else {
            if (!LexBase64Encode((const unsigned char*)str, strlen(str), result, capacity)) { result[0] = '\0'; }
        }
        return true;
    }
    if (function == LEXICAL_URLENCODE && argument_count == 1) {
        static const char hex[] = "0123456789ABCDEF";
        size_t w = 0;
        for (const unsigned char *p = (const unsigned char*)values[0]; *p; ++p) {
            unsigned char c = *p;
            if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
                if (w + 1 >= capacity) break;
                result[w++] = (char)c;
            } else {
                if (w + 3 >= capacity) break;
                result[w++] = '%';
                result[w++] = hex[(c >> 4) & 0xF];
                result[w++] = hex[c & 0xF];
            }
        }
        result[w] = '\0';
        return true;
    }
    if (function == LEXICAL_RANDOM && (argument_count == 0 || argument_count == 2)) {
        long long lo = 0, hi = 32767;
        if (argument_count == 2) {
            if (!ParseLexicalInteger(values[0], &lo) || !ParseLexicalInteger(values[1], &hi)) return false;
            if (hi < lo) { long long t = lo; lo = hi; hi = t; }
        }
        unsigned long long rnd = 0;
        bool got = false;
        HMODULE hB = LoadLibraryA("bcrypt.dll");
        if (hB) {
            PFN_BCryptGenRandom pGen = (PFN_BCryptGenRandom)GetProcAddress(hB, "BCryptGenRandom");
            if (pGen && pGen(NULL, (PUCHAR)&rnd, sizeof(rnd), 2 /* BCRYPT_USE_SYSTEM_PREFERRED_RNG */) == 0) {
                got = true;
            }
            FreeLibrary(hB);
        }
        if (!got) rnd = (unsigned long long)rand();
        unsigned long long span = (unsigned long long)(hi - lo) + 1ULL;
        long long val = (span == 0) ? lo : lo + (long long)(rnd % span);
        snprintf(result, capacity, "%lld", val);
        return true;
    }
    if (function == LEXICAL_GETENV && argument_count == 1) {
        DWORD n = GetEnvironmentVariableA(values[0], result, (DWORD)capacity);
        if (n == 0 || n >= capacity) result[0] = '\0';
        return true;
    }
    if (function == LEXICAL_HOSTNAME && argument_count == 0) {
        DWORD sz = (DWORD)capacity;
        if (!GetComputerNameExA(ComputerNameDnsHostname, result, &sz)) {
            sz = (DWORD)capacity;
            if (!GetComputerNameA(result, &sz)) result[0] = '\0';
        }
        return true;
    }
    if (function == LEXICAL_RESOLVE && argument_count == 1) {
        result[0] = '\0';
        WSADATA wsa;
        bool wsa_ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
        struct addrinfo hints, *res = NULL;
        memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(values[0], NULL, &hints, &res) == 0 && res) {
            char ip[64] = "";
            if (res->ai_family == AF_INET) {
                struct sockaddr_in *sa = (struct sockaddr_in*)res->ai_addr;
                inet_ntop(AF_INET, &sa->sin_addr, ip, (socklen_t)sizeof(ip));
            } else if (res->ai_family == AF_INET6) {
                struct sockaddr_in6 *sa6 = (struct sockaddr_in6*)res->ai_addr;
                inet_ntop(AF_INET6, &sa6->sin6_addr, ip, (socklen_t)sizeof(ip));
            }
            CopyString(result, capacity, ip);
            freeaddrinfo(res);
        }
        if (wsa_ok) WSACleanup();
        return true;
    }
    if (function == LEXICAL_TIMESTAMP && argument_count == 0) {
        snprintf(result, capacity, "%lld", (long long)time(NULL));
        return true;
    }
    if (function == LEXICAL_CONTEXT && argument_count >= 4 && argument_count <= 5) {
        /* F$CONTEXT(type, ctx_symbol, item, value [, qual]) */
        const char *sym_name = arguments[1];
        char trimmed[128] = "";
        CopyString(trimmed, sizeof(trimmed), sym_name);
        char *s = trimmed;
        while (*s && (isspace((unsigned char)*s) || *s == '"')) s++;
        size_t sl = strlen(s);
        while (sl > 0 && (isspace((unsigned char)s[sl - 1]) || s[sl - 1] == '"')) s[--sl] = '\0';
        char ctx_val[512];
        snprintf(ctx_val, sizeof(ctx_val), "%s:%s=%s", values[0], values[2], values[3]);
        if (s[0] && IsValidSymbolName(s)) {
            SetSymbol(ctx, s, ctx_val);
        }
        CopyString(result, capacity, "TRUE");
        return true;
    }
    if (function == LEXICAL_CSID && argument_count == 1) {
        const char *sym_name = arguments[0];
        char trimmed[128] = "";
        CopyString(trimmed, sizeof(trimmed), sym_name);
        char *s = trimmed;
        while (*s && (isspace((unsigned char)*s) || *s == '"')) s++;
        size_t sl = strlen(s);
        while (sl > 0 && (isspace((unsigned char)s[sl - 1]) || s[sl - 1] == '"')) s[--sl] = '\0';
        const char *cur = (s[0] && IsValidSymbolName(s)) ? GetSymbol(ctx, s) : NULL;
        if (cur && strcmp(cur, "DONE") == 0) {
            result[0] = '\0';
        } else {
            if (s[0] && IsValidSymbolName(s)) SetSymbol(ctx, s, "DONE");
            CopyString(result, capacity, "0");
        }
        return true;
    }
    if (function == LEXICAL_SETPRV && argument_count == 1) {
        char list[WCL_MAX_INPUT];
        CopyString(list, sizeof(list), values[0]);
        result[0] = '\0';
        HANDLE hToken = NULL;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
            return true;
        }
        char *tok_ctx = NULL;
        for (char *tok = strtok_s(list, ",; ", &tok_ctx); tok; tok = strtok_s(NULL, ",; ", &tok_ctx)) {
            bool disable = false;
            const char *pname = tok;
            if (_strnicmp(pname, "NO", 2) == 0 && pname[2]) { disable = true; pname += 2; }
            const char *win_priv = pname;
            if (_stricmp(pname, "DEBUG") == 0 || _stricmp(pname, "SETPRV") == 0) win_priv = "SeDebugPrivilege";
            else if (_stricmp(pname, "BACKUP") == 0) win_priv = "SeBackupPrivilege";
            else if (_stricmp(pname, "RESTORE") == 0) win_priv = "SeRestorePrivilege";
            else if (_stricmp(pname, "SHUTDOWN") == 0) win_priv = "SeShutdownPrivilege";
            else if (_stricmp(pname, "TIMEZONE") == 0) win_priv = "SeTimeZonePrivilege";
            else if (_stricmp(pname, "SYSPRV") == 0) win_priv = "SeIncreaseBasePriorityPrivilege";

            TOKEN_PRIVILEGES tp, prev;
            DWORD prev_len = sizeof(prev);
            ZeroMemory(&tp, sizeof(tp));
            ZeroMemory(&prev, sizeof(prev));
            if (LookupPrivilegeValueA(NULL, win_priv, &tp.Privileges[0].Luid)) {
                tp.PrivilegeCount = 1;
                tp.Privileges[0].Attributes = disable ? 0 : SE_PRIVILEGE_ENABLED;
                if (AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(prev), &prev, &prev_len)) {
                    bool was_enabled = (prev.PrivilegeCount > 0 && (prev.Privileges[0].Attributes & SE_PRIVILEGE_ENABLED));
                    if (result[0]) AppendString(result, capacity, ",");
                    if (!was_enabled) AppendString(result, capacity, "NO");
                    AppendString(result, capacity, pname);
                }
            }
        }
        CloseHandle(hToken);
        return true;
    }
    if (function == LEXICAL_LOWER && argument_count == 1) {
        size_t i = 0;
        for (; values[0][i] && i + 1 < capacity; ++i) {
            result[i] = (char)tolower((unsigned char)values[0][i]);
        }
        result[i] = '\0';
        return true;
    }
    if (function == LEXICAL_UPPER && argument_count == 1) {
        size_t i = 0;
        for (; values[0][i] && i + 1 < capacity; ++i) {
            result[i] = (char)toupper((unsigned char)values[0][i]);
        }
        result[i] = '\0';
        return true;
    }
    if (function == LEXICAL_STARTSWITH && argument_count == 2) {
        size_t plen = strlen(values[1]);
        CopyString(result, capacity, (strncmp(values[0], values[1], plen) == 0) ? "TRUE" : "FALSE");
        return true;
    }
    if (function == LEXICAL_ENDSWITH && argument_count == 2) {
        size_t slen = strlen(values[0]), plen = strlen(values[1]);
        bool match = (plen <= slen && strcmp(values[0] + slen - plen, values[1]) == 0);
        CopyString(result, capacity, match ? "TRUE" : "FALSE");
        return true;
    }
    if (function == LEXICAL_CONTAINS && argument_count == 2) {
        CopyString(result, capacity, (strstr(values[0], values[1]) != NULL) ? "TRUE" : "FALSE");
        return true;
    }
    if (function == LEXICAL_REVERSE && argument_count == 1) {
        size_t len = strlen(values[0]);
        if (len >= capacity) len = capacity - 1;
        for (size_t i = 0; i < len; ++i) result[i] = values[0][len - 1 - i];
        result[len] = '\0';
        return true;
    }
    if (function == LEXICAL_PAD && (argument_count == 2 || argument_count == 3)) {
        long long width = 0;
        if (!ParseLexicalInteger(values[1], &width)) return false;
        char pad_ch = (argument_count == 3 && values[2][0]) ? values[2][0] : ' ';
        bool left = (width < 0);
        size_t target = (size_t)(left ? -width : width);
        if (target >= capacity) target = capacity - 1;
        size_t slen = strlen(values[0]);
        if (slen >= target) {
            CopyString(result, capacity, values[0]);
        } else {
            size_t pad = target - slen;
            if (left) {
                memset(result, pad_ch, pad);
                memcpy(result + pad, values[0], slen);
            } else {
                memcpy(result, values[0], slen);
                memset(result + slen, pad_ch, pad);
            }
            result[target] = '\0';
        }
        return true;
    }
    if (function == LEXICAL_REPEAT && argument_count == 2) {
        long long count = 0;
        if (!ParseLexicalInteger(values[1], &count) || count < 0) return false;
        size_t slen = strlen(values[0]), w = 0;
        for (long long i = 0; i < count && slen > 0; ++i) {
            if (w + slen >= capacity) break;
            memcpy(result + w, values[0], slen);
            w += slen;
        }
        result[w] = '\0';
        return true;
    }
    if (function == LEXICAL_INDEX && argument_count == 3) {
        const char *delim = values[0], *str = values[1], *item = values[2];
        size_t dlen = strlen(delim);
        long long found = -1;
        if (dlen > 0) {
            const char *p = str;
            long long idx = 0;
            for (;;) {
                const char *sep = strstr(p, delim);
                size_t tok_len = sep ? (size_t)(sep - p) : strlen(p);
                if (strlen(item) == tok_len && strncmp(p, item, tok_len) == 0) {
                    found = idx;
                    break;
                }
                if (!sep) break;
                p = sep + dlen;
                idx++;
            }
        }
        snprintf(result, capacity, "%lld", found);
        return true;
    }
    if (function == LEXICAL_IS_DIR && argument_count == 1) {
        DWORD attrs = GetFileAttributesA(values[0]);
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            char path[MAX_PATH];
            if (ResolveFileSpecification(ctx, values[0], false, path, sizeof(path))) {
                attrs = GetFileAttributesA(path);
            }
        }
        CopyString(result, capacity, (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) ? "TRUE" : "FALSE");
        return true;
    }
    if (function == LEXICAL_IS_FILE && argument_count == 1) {
        char path[MAX_PATH];
        if (!ResolveFileSpecification(ctx, values[0], false, path, sizeof(path))) {
            CopyString(path, sizeof(path), values[0]);
        }
        DWORD attrs = GetFileAttributesA(path);
        CopyString(result, capacity, (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY)) ? "TRUE" : "FALSE");
        return true;
    }
    if (function == LEXICAL_BASENAME && argument_count == 1) {
        const char *p = values[0];
        const char *s1 = strrchr(p, '\\'), *s2 = strrchr(p, '/');
        const char *base = (s2 && (!s1 || s2 > s1)) ? s2 + 1 : (s1 ? s1 + 1 : p);
        CopyString(result, capacity, base);
        return true;
    }
    if (function == LEXICAL_DIRNAME && argument_count == 1) {
        const char *p = values[0];
        const char *s1 = strrchr(p, '\\'), *s2 = strrchr(p, '/');
        const char *sep = (s2 && (!s1 || s2 > s1)) ? s2 : s1;
        if (!sep) CopyString(result, capacity, ".");
        else if (sep == p) CopyString(result, capacity, "\\");
        else {
            size_t len = (size_t)(sep - p);
            if (len >= capacity) len = capacity - 1;
            memcpy(result, p, len);
            result[len] = '\0';
        }
        return true;
    }
    if (function == LEXICAL_EXTNAME && argument_count == 1) {
        const char *p = values[0];
        const char *s1 = strrchr(p, '\\'), *s2 = strrchr(p, '/');
        const char *base = (s2 && (!s1 || s2 > s1)) ? s2 + 1 : (s1 ? s1 + 1 : p);
        const char *dot = strrchr(base, '.');
        CopyString(result, capacity, dot ? dot : "");
        return true;
    }
    if (function == LEXICAL_JOIN_PATH && argument_count == 2) {
        const char *a = values[0], *b = values[1];
        size_t alen = strlen(a);
        while (*b == '\\' || *b == '/') b++;
        bool a_has_sep = (alen > 0 && (a[alen - 1] == '\\' || a[alen - 1] == '/'));
        if (alen == 0) CopyString(result, capacity, b);
        else if (!b[0]) CopyString(result, capacity, a);
        else snprintf(result, capacity, "%s%s%s", a, a_has_sep ? "" : "\\", b);
        return true;
    }
    if (function == LEXICAL_READ_ALL && argument_count == 1) {
        char path[MAX_PATH];
        result[0] = '\0';
        if (!ResolveFileSpecification(ctx, values[0], false, path, sizeof(path))) return true;
        FILE *f = NULL;
        if (fopen_s(&f, path, "rb") == 0 && f) {
            size_t n = fread(result, 1, capacity - 1, f);
            result[n] = '\0';
            fclose(f);
        }
        return true;
    }
    if (function == LEXICAL_FILE_TIME && (argument_count == 1 || argument_count == 2)) {
        char path[MAX_PATH];
        const char *which = (argument_count == 2) ? values[1] : "MODIFIED";
        result[0] = '\0';
        if (!ResolveFileSpecification(ctx, values[0], false, path, sizeof(path))) return true;
        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (GetFileAttributesExA(path, GetFileExInfoStandard, &fad)) {
            FILETIME ft = fad.ftLastWriteTime;
            if (_stricmp(which, "CREATED") == 0) ft = fad.ftCreationTime;
            else if (_stricmp(which, "ACCESSED") == 0) ft = fad.ftLastAccessTime;
            FILETIME lft;
            SYSTEMTIME st;
            if (FileTimeToLocalFileTime(&ft, &lft) && FileTimeToSystemTime(&lft, &st)) {
                snprintf(result, capacity, "%04u-%02u-%02u %02u:%02u:%02u",
                    st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
            }
        }
        return true;
    }
    if ((function == LEXICAL_DISK_FREE || function == LEXICAL_DISK_TOTAL) && argument_count == 1) {
        ULARGE_INTEGER free_avail, total_bytes, total_free;
        if (GetDiskFreeSpaceExA(values[0][0] ? values[0] : ".", &free_avail, &total_bytes, &total_free)) {
            ULONGLONG v = (function == LEXICAL_DISK_FREE) ? free_avail.QuadPart : total_bytes.QuadPart;
            snprintf(result, capacity, "%llu", (unsigned long long)v);
        } else {
            CopyString(result, capacity, "0");
        }
        return true;
    }
    if (function == LEXICAL_HEX && argument_count == 1) {
        long long v = 0;
        if (!ParseLexicalInteger(values[0], &v)) return false;
        snprintf(result, capacity, "%llX", (unsigned long long)v);
        return true;
    }
    if (function == LEXICAL_DEC && argument_count == 1) {
        const char *p = values[0];
        while (isspace((unsigned char)*p)) p++;
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
        else if (p[0] == '%') p++;
        long long val = 0;
        while (*p) {
            int d = LexHexDigit(*p++);
            if (d < 0) break;
            val = (val << 4) | d;
        }
        snprintf(result, capacity, "%lld", val);
        return true;
    }
    if (function == LEXICAL_MIN && argument_count == 2) {
        long long a = 0, b = 0;
        if (!ParseLexicalInteger(values[0], &a) || !ParseLexicalInteger(values[1], &b)) return false;
        snprintf(result, capacity, "%lld", (a < b) ? a : b);
        return true;
    }
    if (function == LEXICAL_MAX && argument_count == 2) {
        long long a = 0, b = 0;
        if (!ParseLexicalInteger(values[0], &a) || !ParseLexicalInteger(values[1], &b)) return false;
        snprintf(result, capacity, "%lld", (a > b) ? a : b);
        return true;
    }
    if (function == LEXICAL_ABS && argument_count == 1) {
        long long a = 0;
        if (!ParseLexicalInteger(values[0], &a)) return false;
        snprintf(result, capacity, "%lld", (a < 0) ? -a : a);
        return true;
    }
    if (function == LEXICAL_CLAMP && argument_count == 3) {
        long long v = 0, lo = 0, hi = 0;
        if (!ParseLexicalInteger(values[0], &v) ||
            !ParseLexicalInteger(values[1], &lo) ||
            !ParseLexicalInteger(values[2], &hi)) return false;
        if (lo > hi) { long long t = lo; lo = hi; hi = t; }
        if (v < lo) v = lo;
        if (v > hi) v = hi;
        snprintf(result, capacity, "%lld", v);
        return true;
    }
    if (function == LEXICAL_URLDECODE && argument_count == 1) {
        size_t w = 0;
        for (const char *p = values[0]; *p && w + 1 < capacity; ) {
            if (*p == '+') {
                result[w++] = ' ';
                p++;
            } else if (*p == '%' && LexHexDigit(p[1]) >= 0 && LexHexDigit(p[2]) >= 0) {
                result[w++] = (char)((LexHexDigit(p[1]) << 4) | LexHexDigit(p[2]));
                p += 3;
            } else {
                result[w++] = *p++;
            }
        }
        result[w] = '\0';
        return true;
    }
    if (function == LEXICAL_HTML_ESCAPE && argument_count == 1) {
        size_t w = 0;
        for (const char *p = values[0]; *p; ++p) {
            const char *rep = NULL;
            if (*p == '&') rep = "&amp;";
            else if (*p == '<') rep = "&lt;";
            else if (*p == '>') rep = "&gt;";
            else if (*p == '"') rep = "&quot;";
            else if (*p == '\'') rep = "&#39;";
            if (rep) {
                size_t rl = strlen(rep);
                if (w + rl >= capacity) break;
                memcpy(result + w, rep, rl);
                w += rl;
            } else {
                if (w + 1 >= capacity) break;
                result[w++] = *p;
            }
        }
        result[w] = '\0';
        return true;
    }
    if (function == LEXICAL_IS_ADMIN && argument_count == 0) {
        BOOL is_admin = FALSE;
        HANDLE hToken = NULL;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken)) {
            TOKEN_ELEVATION elev;
            DWORD sz = sizeof(elev);
            if (GetTokenInformation(hToken, TokenElevation, &elev, sizeof(elev), &sz)) {
                is_admin = (elev.TokenIsElevated != 0);
            }
            CloseHandle(hToken);
        }
        CopyString(result, capacity, is_admin ? "TRUE" : "FALSE");
        return true;
    }
    if (function == LEXICAL_EXIT_CODE && argument_count == 0) {
        snprintf(result, capacity, "%lu", (unsigned long)ctx->last_status);
        return true;
    }
    if (function == LEXICAL_OS_VERSION && argument_count == 0) {
        char cur_ver[32] = "10.0";
        char build[32] = "0";
        DWORD sz = sizeof(cur_ver);
        RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
            "CurrentVersion", RRF_RT_REG_SZ, NULL, cur_ver, &sz);
        sz = sizeof(build);
        RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
            "CurrentBuildNumber", RRF_RT_REG_SZ, NULL, build, &sz);
        snprintf(result, capacity, "%s.%s", cur_ver, build);
        return true;
    }
    if (function == LEXICAL_ARCH && argument_count == 0) {
        SYSTEM_INFO si;
        GetNativeSystemInfo(&si);
        const char *arch = "unknown";
        if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64) arch = "x64";
        else if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) arch = "ARM64";
        else if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL) arch = "x86";
        CopyString(result, capacity, arch);
        return true;
    }
    if (function == LEXICAL_SHA256_STR && argument_count == 1) {
        if (!LexHashBytes((const unsigned char*)values[0], strlen(values[0]), L"SHA256", result, capacity)) {
            result[0] = '\0';
        }
        return true;
    }
    return false;
}

bool ExpandSymbolsInternal(ExecutionContext *ctx, const char *source, char *dest,
    size_t capacity, int depth) {
    if (depth > 16 || capacity == 0) return false;
    size_t written = 0;
    bool in_double_quotes = false;
    for (size_t i = 0; source[i];) {
        if ((source[i] == 'F' || source[i] == 'f') && source[i + 1] == '$') {
            size_t name_start = i + 2;
            size_t name_end = name_start;
            while (isalnum((unsigned char)source[name_end]) || source[name_end] == '_') name_end++;
            char name[32];
            size_t name_length = name_end - name_start;
            if (name_length >= sizeof(name)) return false;
            memcpy(name, source + name_start, name_length);
            name[name_length] = '\0';

            LexicalFunction function;
            bool recognized = true;
            if (_stricmp(name, "LENGTH") == 0) function = LEXICAL_LENGTH;
            else if (_stricmp(name, "EXTRACT") == 0) function = LEXICAL_EXTRACT;
            else if (_stricmp(name, "LOCATE") == 0) function = LEXICAL_LOCATE;
            else if (_stricmp(name, "ELEMENT") == 0) function = LEXICAL_ELEMENT;
            else if (_stricmp(name, "EDIT") == 0) function = LEXICAL_EDIT;
            else if (_stricmp(name, "SEARCH") == 0) function = LEXICAL_SEARCH;
            else if (_stricmp(name, "ENVIRONMENT") == 0) function = LEXICAL_ENVIRONMENT;
            else if (_stricmp(name, "INTEGER") == 0) function = LEXICAL_INTEGER;
            else if (_stricmp(name, "STRING") == 0) function = LEXICAL_STRING;
            else if (_stricmp(name, "VERIFY") == 0) function = LEXICAL_VERIFY;
            else if (_stricmp(name, "TIME") == 0) function = LEXICAL_TIME;
            else if (_stricmp(name, "GETSYI") == 0) function = LEXICAL_GETSYI;
            else if (_stricmp(name, "GETJPI") == 0) function = LEXICAL_GETJPI;
            else if (_stricmp(name, "GETDVI") == 0) function = LEXICAL_GETDVI;
            else if (_stricmp(name, "FILE_ATTRIBUTES") == 0) function = LEXICAL_FILE_ATTRIBUTES;
            else if (_stricmp(name, "PARSE") == 0) function = LEXICAL_PARSE;
            else if (_stricmp(name, "TRNLNM") == 0) function = LEXICAL_TRNLNM;
            else if (_stricmp(name, "PRIVILEGE") == 0) function = LEXICAL_PRIVILEGE;
            else if (_stricmp(name, "REGISTRY") == 0) function = LEXICAL_REGISTRY;
            else if (_stricmp(name, "TYPE") == 0) function = LEXICAL_TYPE;
            else if (_stricmp(name, "CVTIME") == 0) function = LEXICAL_CVTIME;
            else if (_stricmp(name, "USER") == 0) function = LEXICAL_USER;
            else if (_stricmp(name, "PROCESS") == 0) function = LEXICAL_PROCESS;
            else if (_stricmp(name, "DIRECTORY") == 0) function = LEXICAL_DIRECTORY;
            else if (_stricmp(name, "MODE") == 0) function = LEXICAL_MODE;
            else if (_stricmp(name, "MESSAGE") == 0) function = LEXICAL_MESSAGE;
            else if (_stricmp(name, "FAO") == 0) function = LEXICAL_FAO;
            else if (_stricmp(name, "CVUI") == 0) function = LEXICAL_CVUI;
            else if (_stricmp(name, "CVSI") == 0) function = LEXICAL_CVSI;
            else if (_stricmp(name, "UNIQUE") == 0) function = LEXICAL_UNIQUE;
            else if (_stricmp(name, "GETQUI") == 0) function = LEXICAL_GETQUI;
            else if (_stricmp(name, "CLOUD") == 0) function = LEXICAL_CLOUD;
            else if (_stricmp(name, "JSON") == 0) function = LEXICAL_JSON;
            else if (_stricmp(name, "MATCH_WILD") == 0) function = LEXICAL_MATCH_WILD;
            else if (_stricmp(name, "EXISTS") == 0) function = LEXICAL_EXISTS;
            else if (_stricmp(name, "DEVICE") == 0) function = LEXICAL_DEVICE;
            else if (_stricmp(name, "PID") == 0) function = LEXICAL_PID;
            else if (_stricmp(name, "DELTA_TIME") == 0) function = LEXICAL_DELTA_TIME;
            else if (_stricmp(name, "CLIPBOARD") == 0) function = LEXICAL_CLIPBOARD;
            else if (_stricmp(name, "REPLACE") == 0) function = LEXICAL_REPLACE;
            else if (_stricmp(name, "TRIM") == 0) function = LEXICAL_TRIM;
            else if (_stricmp(name, "SPLIT_COUNT") == 0) function = LEXICAL_SPLIT_COUNT;
            else if (_stricmp(name, "REGEX_MATCH") == 0) function = LEXICAL_REGEX_MATCH;
            else if (_stricmp(name, "REGEX_REPLACE") == 0) function = LEXICAL_REGEX_REPLACE;
            else if (_stricmp(name, "CSV") == 0) function = LEXICAL_CSV;
            else if (_stricmp(name, "HASH") == 0) function = LEXICAL_HASH;
            else if (_stricmp(name, "READ_LINE") == 0) function = LEXICAL_READ_LINE;
            else if (_stricmp(name, "LINE_COUNT") == 0) function = LEXICAL_LINE_COUNT;
            else if (_stricmp(name, "REALPATH") == 0 || _stricmp(name, "ABSOLUTE") == 0) function = LEXICAL_REALPATH;
            else if (_stricmp(name, "FILE_SIZE") == 0) function = LEXICAL_FILE_SIZE;
            else if (_stricmp(name, "TEMP") == 0) function = LEXICAL_TEMP;
            else if (_stricmp(name, "BASE64") == 0) function = LEXICAL_BASE64;
            else if (_stricmp(name, "URLENCODE") == 0) function = LEXICAL_URLENCODE;
            else if (_stricmp(name, "RANDOM") == 0) function = LEXICAL_RANDOM;
            else if (_stricmp(name, "GETENV") == 0) function = LEXICAL_GETENV;
            else if (_stricmp(name, "HOSTNAME") == 0) function = LEXICAL_HOSTNAME;
            else if (_stricmp(name, "RESOLVE") == 0) function = LEXICAL_RESOLVE;
            else if (_stricmp(name, "TIMESTAMP") == 0) function = LEXICAL_TIMESTAMP;
            else if (_stricmp(name, "CONTEXT") == 0) function = LEXICAL_CONTEXT;
            else if (_stricmp(name, "CSID") == 0) function = LEXICAL_CSID;
            else if (_stricmp(name, "SETPRV") == 0) function = LEXICAL_SETPRV;
            else if (_stricmp(name, "LOWER") == 0) function = LEXICAL_LOWER;
            else if (_stricmp(name, "UPPER") == 0) function = LEXICAL_UPPER;
            else if (_stricmp(name, "STARTSWITH") == 0) function = LEXICAL_STARTSWITH;
            else if (_stricmp(name, "ENDSWITH") == 0) function = LEXICAL_ENDSWITH;
            else if (_stricmp(name, "CONTAINS") == 0) function = LEXICAL_CONTAINS;
            else if (_stricmp(name, "REVERSE") == 0) function = LEXICAL_REVERSE;
            else if (_stricmp(name, "PAD") == 0) function = LEXICAL_PAD;
            else if (_stricmp(name, "REPEAT") == 0) function = LEXICAL_REPEAT;
            else if (_stricmp(name, "INDEX") == 0) function = LEXICAL_INDEX;
            else if (_stricmp(name, "IS_DIR") == 0) function = LEXICAL_IS_DIR;
            else if (_stricmp(name, "IS_FILE") == 0) function = LEXICAL_IS_FILE;
            else if (_stricmp(name, "BASENAME") == 0) function = LEXICAL_BASENAME;
            else if (_stricmp(name, "DIRNAME") == 0) function = LEXICAL_DIRNAME;
            else if (_stricmp(name, "EXTNAME") == 0) function = LEXICAL_EXTNAME;
            else if (_stricmp(name, "JOIN_PATH") == 0) function = LEXICAL_JOIN_PATH;
            else if (_stricmp(name, "READ_ALL") == 0) function = LEXICAL_READ_ALL;
            else if (_stricmp(name, "FILE_TIME") == 0) function = LEXICAL_FILE_TIME;
            else if (_stricmp(name, "DISK_FREE") == 0) function = LEXICAL_DISK_FREE;
            else if (_stricmp(name, "DISK_TOTAL") == 0) function = LEXICAL_DISK_TOTAL;
            else if (_stricmp(name, "HEX") == 0) function = LEXICAL_HEX;
            else if (_stricmp(name, "DEC") == 0) function = LEXICAL_DEC;
            else if (_stricmp(name, "MIN") == 0) function = LEXICAL_MIN;
            else if (_stricmp(name, "MAX") == 0) function = LEXICAL_MAX;
            else if (_stricmp(name, "ABS") == 0) function = LEXICAL_ABS;
            else if (_stricmp(name, "CLAMP") == 0) function = LEXICAL_CLAMP;
            else if (_stricmp(name, "UUID") == 0) function = LEXICAL_UNIQUE;
            else if (_stricmp(name, "URLDECODE") == 0) function = LEXICAL_URLDECODE;
            else if (_stricmp(name, "HTML_ESCAPE") == 0) function = LEXICAL_HTML_ESCAPE;
            else if (_stricmp(name, "IS_ADMIN") == 0) function = LEXICAL_IS_ADMIN;
            else if (_stricmp(name, "EXIT_CODE") == 0 || _stricmp(name, "STATUS") == 0) function = LEXICAL_EXIT_CODE;
            else if (_stricmp(name, "OS_VERSION") == 0) function = LEXICAL_OS_VERSION;
            else if (_stricmp(name, "ARCH") == 0) function = LEXICAL_ARCH;
            else if (_stricmp(name, "SHA256_STR") == 0) function = LEXICAL_SHA256_STR;
            else recognized = false;

            if (recognized) {
                const char *open = source + name_end;
                while (isspace((unsigned char)*open)) open++;
                if (*open != '(') return false;
                char arguments[WCL_MAX_LEXICAL_ARGS][WCL_MAX_INPUT];
                int argument_count;
                const char *after_function;
                char value[WCL_MAX_INPUT];
                if (!ParseLexicalArguments(open, arguments, &argument_count, &after_function) ||
                    !EvaluateLexicalFunction(ctx, function, arguments, argument_count, value, sizeof(value), depth)) {
                    return false;
                }
                size_t value_length = strlen(value);
                if (value_length >= capacity - written) return false;
                memcpy(dest + written, value, value_length);
                written += value_length;
                i = (size_t)(after_function - source);
                continue;
            }
        }

        if (source[i] == '\'') {
            bool recursive_substitution = !in_double_quotes;
            size_t name_start = i + 1;
            if (in_double_quotes) {
                if (source[i + 1] != '\'') {
                    if (written + 1 >= capacity) return false;
                    dest[written++] = source[i++];
                    continue;
                }
                name_start++;
            }
            const char *closing_quote = strchr(source + name_start, '\'');
            if (!closing_quote || closing_quote == source + name_start) return false;
            size_t name_length = (size_t)(closing_quote - (source + name_start));
            if (name_length >= WCL_MAX_INPUT) return false;
            char name[WCL_MAX_INPUT];
            char value[WCL_MAX_INPUT];
            memcpy(name, source + name_start, name_length);
            name[name_length] = '\0';

            if ((name[0] == 'F' || name[0] == 'f') && name[1] == '$') {
                if (!ExpandSymbolsInternal(ctx, name, value, sizeof(value), depth + 1)) return false;
            } else {
                const char *symbol = GetSymbol(ctx, name);
                if (!symbol) return false;
                if (recursive_substitution) {
                    if (!ExpandSymbolsInternal(ctx, symbol, value, sizeof(value), depth + 1)) return false;
                } else {
                    CopyString(value, sizeof(value), symbol);
                }
            }
            size_t value_length = strlen(value);
            if (value_length >= capacity - written) return false;
            memcpy(dest + written, value, value_length);
            written += value_length;
            i = (size_t)(closing_quote - source) + 1;
            continue;
        }

        if (source[i] != '&') {
            if (written + 1 >= capacity) return false;
            if (source[i] == '"') in_double_quotes = !in_double_quotes;
            dest[written++] = source[i++];
            continue;
        }
        if (source[i + 1] == '&') {
            if (written + 1 >= capacity) return false;
            dest[written++] = '&';
            i += 2;
            continue;
        }
        size_t start = i + 1;
        size_t end = start;
        while (IsSymbolNameChar((unsigned char)source[end])) end++;
        if (end == start) {
            if (written + 1 >= capacity) return false;
            dest[written++] = source[i++];
            continue;
        }
        size_t name_length = end - start;
        if (name_length >= 64) return false;
        char name[64];
        memcpy(name, source + start, name_length);
        name[name_length] = '\0';
        const char *value = GetSymbol(ctx, name);
        if (!value) return false;
        size_t value_length = strlen(value);
        if (value_length >= capacity - written) return false;
        memcpy(dest + written, value, value_length);
        written += value_length;
        i = end;
    }
    dest[written] = '\0';
    return true;
}

bool ExpandSymbols(ExecutionContext *ctx, const char *source, char *dest, size_t capacity) {
    return ExpandSymbolsInternal(ctx, source, dest, capacity, 0);
}

typedef struct NumericExpression {
    const char *cursor;
    bool valid;
} NumericExpression;

static void SkipNumericSpaces(NumericExpression *expression) {
    while (isspace((unsigned char)*expression->cursor)) expression->cursor++;
}

static bool ParseNumericExpression(NumericExpression *expression, long long *value);

static bool ParseNumericFactor(NumericExpression *expression, long long *value) {
    SkipNumericSpaces(expression);
    if (*expression->cursor == '+') {
        expression->cursor++;
        return ParseNumericFactor(expression, value);
    }
    if (*expression->cursor == '-') {
        expression->cursor++;
        if (!ParseNumericFactor(expression, value) || *value == LLONG_MIN) return false;
        *value = -*value;
        return true;
    }
    if (*expression->cursor == '(') {
        expression->cursor++;
        if (!ParseNumericExpression(expression, value)) return false;
        SkipNumericSpaces(expression);
        if (*expression->cursor != ')') return false;
        expression->cursor++;
        return true;
    }

    errno = 0;
    char *end = NULL;
    long long parsed = strtoll(expression->cursor, &end, 10);
    if (end == expression->cursor || errno == ERANGE) return false;
    expression->cursor = end;
    *value = parsed;
    return true;
}

static bool ParseNumericTerm(NumericExpression *expression, long long *value) {
    if (!ParseNumericFactor(expression, value)) return false;
    for (;;) {
        SkipNumericSpaces(expression);
        char op = *expression->cursor;
        if (op != '*' && op != '/' && op != '%') return true;
        expression->cursor++;
        long long right;
        if (!ParseNumericFactor(expression, &right)) return false;
        if (op == '*') {
            if (*value > 0) {
                if ((right > 0 && *value > LLONG_MAX / right) ||
                    (right < 0 && right < LLONG_MIN / *value)) return false;
            } else if (*value < 0) {
                if ((right > 0 && *value < LLONG_MIN / right) ||
                    (right < 0 && *value < LLONG_MAX / right)) return false;
            }
            *value *= right;
        } else {
            if (!right || (*value == LLONG_MIN && right == -1)) return false;
            if (op == '/') *value /= right;
            else *value %= right;
        }
    }
}

static bool ParseNumericExpression(NumericExpression *expression, long long *value) {
    if (!ParseNumericTerm(expression, value)) return false;
    for (;;) {
        SkipNumericSpaces(expression);
        char op = *expression->cursor;
        if (op != '+' && op != '-') return true;
        expression->cursor++;
        long long right;
        if (!ParseNumericTerm(expression, &right)) return false;
        if (op == '+') {
            if ((right > 0 && *value > LLONG_MAX - right) ||
                (right < 0 && *value < LLONG_MIN - right)) return false;
            *value += right;
        } else {
            if ((right < 0 && *value > LLONG_MAX + right) ||
                (right > 0 && *value < LLONG_MIN + right)) return false;
            *value -= right;
        }
    }
}

static bool EvaluateNumericExpression(const char *text, long long *value) {
    NumericExpression expression = { text, true };
    if (!ParseNumericExpression(&expression, value)) return false;
    SkipNumericSpaces(&expression);
    return *expression.cursor == '\0';
}

bool IsTopLevelStringFunction(const char *expression) {
    while (isspace((unsigned char)*expression)) expression++;
    if (_strnicmp(expression, "F$", 2) == 0) return true;
    return false;
}

bool TryAssignSymbol(ExecutionContext *ctx, const char *line, bool *handled) {
    *handled = false;
    const char *equals = NULL;
    bool quoted = false;
    for (const char *p = line; *p; ++p) {
        if (*p == '"') quoted = !quoted;
        else if (*p == '=' && !quoted) {
            equals = p;
            break;
        }
    }
    if (!equals) return true;

    /* Detect DCL assignment operators: :=, :==, ==, = */
    const char *op_start = equals;
    if (op_start > line && *(op_start - 1) == ':') op_start--;
    const char *op_end = equals + 1;
    if (*op_end == '=') op_end++;

    bool is_command_assign = (op_start < equals && *op_start == ':'); /* := or :== */

    const char *name_start = line;
    const char *name_end = op_start;
    while (name_start < name_end && isspace((unsigned char)*name_start)) name_start++;
    while (name_end > name_start && isspace((unsigned char)name_end[-1])) name_end--;
    size_t name_length = (size_t)(name_end - name_start);
    if (!name_length || name_length >= 64) return true;

    char name[64];
    memcpy(name, name_start, name_length);
    name[name_length] = '\0';
    if (!IsValidSymbolName(name)) return true;
    *handled = true;

    const char *value_start = op_end;
    while (*value_start && isspace((unsigned char)*value_start)) value_start++;
    const char *value_end = line + strlen(line);
    while (value_end > value_start && isspace((unsigned char)value_end[-1])) value_end--;
    bool quoted_value = value_end - value_start >= 2 &&
        value_start[0] == '"' && value_end[-1] == '"';
    if (quoted_value) {
        value_start++;
        value_end--;
    }
    size_t value_length = (size_t)(value_end - value_start);
    if (value_length >= WCL_MAX_INPUT) return false;
    char raw_value[WCL_MAX_INPUT];
    char expanded_value[WCL_MAX_INPUT];
    char numeric_value[WCL_MAX_INPUT];
    memcpy(raw_value, value_start, value_length);
    raw_value[value_length] = '\0';
    if (!ExpandSymbols(ctx, raw_value, expanded_value, sizeof(expanded_value))) return false;
    bool string_result = quoted_value || is_command_assign || IsTopLevelStringFunction(raw_value);
    if (!string_result && (isdigit((unsigned char)expanded_value[0]) ||
        expanded_value[0] == '-' || expanded_value[0] == '+' || expanded_value[0] == '(')) {
        long long number;
        if (!EvaluateNumericExpression(expanded_value, &number)) return false;
        snprintf(numeric_value, sizeof(numeric_value), "%lld", number);
        return SetSymbol(ctx, name, numeric_value);
    }
    return SetSymbol(ctx, name, expanded_value);
}

/* ----------------------------------------------------------------------------
 * Qualifier Parser Helper Methods
 * ---------------------------------------------------------------------------- */
