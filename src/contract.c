/*
 * A content contract in C - an example of a module of one's own, which
 * ADR-0042 decision 3 makes an external module behind the C ABI, compiled
 * by its author. ADR-0012: the header is the boundary, so this file includes
 * xmip_module.h and nothing of Xmip's Rust. It is the reference the other
 * examples follow: the same entrypoint, the same contract table, the same
 * lifecycle.
 *
 * What it claims: well-formedness is bytes - a Stream this contract sees is
 * read to its end and held (ADR-0042 decision 1). A descriptor a Location
 * binds is kept and reported back by `implies` under the key "descriptor";
 * a C contract with a real standard replaces `judge` and nothing else.
 *
 * C23 (ISO/IEC 9899:2024) in the part of it MSVC's C compiler takes under
 * /std:clatest: attributes and designated initializers, not nullptr or
 * constexpr.
 */

#include "xmip_module.h"

#include <stdlib.h>
#include <string.h>

/* The most a single diagnostic message may say. */
#define XMIP_C_MESSAGE_MAX 256

typedef struct
{
    char *descriptor;
    size_t descriptor_len;
} Contract;

typedef struct
{
    /* Diagnostics are borrowed until the next call, so they live here. */
    XmipDiagnostic diagnostic;
    char message[XMIP_C_MESSAGE_MAX];
    char error[XMIP_C_MESSAGE_MAX];
} State;

static XmipStr str_of(const char *text, size_t len)
{
    return (XmipStr){.ptr = (const uint8_t *)text, .len = len};
}

/* A borrowed XmipStr over a null-terminated string. */
static XmipStr literal(const char *text)
{
    return str_of(text, strlen(text));
}

/* Header section 8: lifecycle. Nothing to configure, start or stop here. */
static XmipStatus configure([[maybe_unused]] void *state, [[maybe_unused]] XmipStr toml)
{
    return XMIP_OK;
}

static XmipStatus start([[maybe_unused]] void *state)
{
    return XMIP_OK;
}

static XmipStatus stop([[maybe_unused]] void *state)
{
    return XMIP_OK;
}

static XmipStatus load([[maybe_unused]] void *state, XmipStr descriptor, void **out_contract)
{
    if (out_contract == NULL)
    {
        return XMIP_E_INVALID;
    }
    Contract *contract = calloc(1, sizeof *contract);
    if (contract == NULL)
    {
        return XMIP_E_CAPACITY;
    }
    if (descriptor.len > 0)
    {
        contract->descriptor = malloc(descriptor.len);
        if (contract->descriptor == NULL)
        {
            free(contract);
            return XMIP_E_CAPACITY;
        }
        memcpy(contract->descriptor, descriptor.ptr, descriptor.len);
        contract->descriptor_len = descriptor.len;
    }
    *out_contract = contract;
    return XMIP_OK;
}

static void release([[maybe_unused]] void *state, void *contract)
{
    Contract *c = contract;
    if (c == NULL)
    {
        return;
    }
    free(c->descriptor);
    free(c);
}

/*
 * Judge the bytes read so far. The identity contract holds everything; a
 * contract with a standard replaces this function. Return 0 to hold, or fill
 * the diagnostic and return its code.
 */
static XmipStatus judge([[maybe_unused]] State *s, [[maybe_unused]] const Contract *c,
                        [[maybe_unused]] const uint8_t *bytes, [[maybe_unused]] size_t len)
{
    return XMIP_OK;
}

static XmipStatus validate(void *state, void *contract, const XmipReader *in,
                           const XmipDiagnostic **out, size_t *out_len)
{
    State *s = state;
    if (s == NULL || in == NULL || in->read == NULL || out == NULL || out_len == NULL)
    {
        return XMIP_E_INVALID;
    }
    *out = NULL;
    *out_len = 0;
    uint8_t *bytes = NULL;
    size_t len = 0;
    size_t cap = 0;
    for (;;)
    {
        if (cap - len < 4096)
        {
            size_t grown = cap == 0 ? 8192 : cap * 2;
            uint8_t *bigger = realloc(bytes, grown);
            if (bigger == NULL)
            {
                free(bytes);
                return XMIP_E_CAPACITY;
            }
            bytes = bigger;
            cap = grown;
        }
        int64_t got = in->read(in->ctx, bytes + len, cap - len);
        if (got < 0)
        {
            free(bytes);
            return (XmipStatus)got;
        }
        if (got == 0)
        {
            break;
        }
        len += (size_t)got;
    }
    XmipStatus verdict = judge(s, contract, bytes, len);
    free(bytes);
    if (verdict != XMIP_OK)
    {
        *out = &s->diagnostic;
        *out_len = 1;
    }
    return verdict;
}

static XmipStatus implies([[maybe_unused]] void *state, void *contract, XmipStr key,
                          XmipStr *out)
{
    const Contract *c = contract;
    if (c == NULL || out == NULL)
    {
        return XMIP_E_INVALID;
    }
    if (key.len == sizeof "descriptor" - 1 && memcmp(key.ptr, "descriptor", key.len) == 0 &&
        c->descriptor_len > 0)
    {
        *out = str_of(c->descriptor, c->descriptor_len);
        return XMIP_OK;
    }
    return XMIP_E_NOT_FOUND;
}

static XmipStr last_error(void *state)
{
    State *s = state;
    return literal(s->error);
}

static void destroy(void *state)
{
    free(state);
}

static const XmipContractVtable VTABLE = {
    .header =
        {
            .trait_major = 1u,
            .trait_minor = 0u,
            .configure = configure,
            .start = start,
            .stop = stop,
        },
    .load = load,
    .release = release,
    .validate = validate,
    .implies = implies,
};

XMIP_EXPORT XmipStatus xmip_create_module_v1(const XmipHost *host, XmipModule *out)
{
    if (host == NULL || out == NULL)
    {
        return XMIP_E_INVALID;
    }
    /* Section 7: a foreign abi_version is refused here, *out untouched. */
    if (host->abi_version != XMIP_ABI_VERSION)
    {
        return XMIP_E_UNSUPPORTED;
    }
    State *state = calloc(1, sizeof *state);
    if (state == NULL)
    {
        return XMIP_E_CAPACITY;
    }
    state->diagnostic = (XmipDiagnostic){
        .code = XMIP_E_CONTRACT,
        .message = str_of(state->message, 0),
        .location = literal(""),
        .offset = UINT64_MAX,
    };
    *out = (XmipModule){
        .descriptor =
            {
                .abi_version = XMIP_ABI_VERSION,
                .provider = literal("core"),
                .module = literal("contract"),
                .standard = literal("c"),
                .trait_major = 1u,
                .trait_minor = 0u,
                .module_major = 0u,
                .module_minor = 1u,
                .module_patch = 0u,
            },
        .state = state,
        .vtable = &VTABLE,
        .last_error = last_error,
        .destroy = destroy,
    };
    return XMIP_OK;
}
