// A content contract in C++ - an example of a module of one's own, which
// ADR-0042 decision 3 makes an external module behind the C ABI, compiled by
// its author. ADR-0012: the header is the boundary, so this file includes
// xmip_module.h under extern "C" and nothing of Xmip's Rust. The table the
// host sees is plain C; behind it a class holds the state, and exceptions
// never cross the boundary - every entry point that can throw catches and
// answers a status.
//
// What it claims: well-formedness is bytes (ADR-0042 decision 1). A C++
// contract with a real standard overrides `judge` and nothing else. C++23.

#include "xmip_module.h"

#include <cstring>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    XmipStr str_of(std::string_view text)
    {
        return {.ptr = reinterpret_cast<const uint8_t *>(text.data()), .len = text.size()};
    }

    struct Contract
    {
        std::string descriptor;
    };

    class Module
    {
    public:
        // Judge the whole stream. The identity contract holds everything;
        // return a message to refuse, empty to hold.
        virtual std::string judge(const Contract &, std::span<const uint8_t>)
        {
            return {};
        }
        virtual ~Module() = default;

        XmipStatus validate(const Contract *contract, const XmipReader &in,
                            const XmipDiagnostic **out, size_t *out_len)
        {
            std::vector<uint8_t> bytes;
            std::vector<uint8_t> chunk(8192);
            for (;;)
            {
                int64_t got = in.read(in.ctx, chunk.data(), chunk.size());
                if (got < 0)
                {
                    return static_cast<XmipStatus>(got);
                }
                if (got == 0)
                {
                    break;
                }
                bytes.insert(bytes.end(), chunk.begin(), chunk.begin() + got);
            }
            message_ = judge(*contract, bytes);
            *out = nullptr;
            *out_len = 0;
            if (message_.empty())
            {
                return XMIP_OK;
            }
            diagnostic_ = {
                .code = XMIP_E_CONTRACT,
                .message = str_of(message_),
                .location = str_of({}),
                .offset = UINT64_MAX,
            };
            *out = &diagnostic_;
            *out_len = 1;
            return XMIP_E_CONTRACT;
        }

        XmipStr last_error() const noexcept
        {
            return str_of(error_);
        }
        // What failed, said by a literal: nothing here allocates while an
        // exception is being answered.
        void fail(std::string_view what) noexcept
        {
            error_ = what;
        }

    private:
        XmipDiagnostic diagnostic_{};
        std::string message_;
        std::string_view error_;
    };

    Module *as_module(void *state)
    {
        return static_cast<Module *>(state);
    }

    XmipStatus configure(void *, XmipStr)
    {
        return XMIP_OK;
    }
    XmipStatus start(void *)
    {
        return XMIP_OK;
    }
    XmipStatus stop(void *)
    {
        return XMIP_OK;
    }

    XmipStatus load(void *state, XmipStr descriptor, void **out_contract)
    {
        if (state == nullptr || out_contract == nullptr)
        {
            return XMIP_E_INVALID;
        }
        try
        {
            *out_contract = new Contract{
                std::string(reinterpret_cast<const char *>(descriptor.ptr), descriptor.len)};
            return XMIP_OK;
        }
        catch (const std::bad_alloc &)
        {
            as_module(state)->fail("out of memory while keeping the descriptor");
            return XMIP_E_CAPACITY;
        }
        catch (...)
        {
            as_module(state)->fail("an exception reached the boundary");
            return XMIP_E_INTERNAL;
        }
    }

    void release(void *, void *contract)
    {
        delete static_cast<Contract *>(contract);
    }

    XmipStatus validate(void *state, void *contract, const XmipReader *in,
                        const XmipDiagnostic **out, size_t *out_len)
    {
        if (state == nullptr || in == nullptr || in->read == nullptr || out == nullptr ||
            out_len == nullptr)
        {
            return XMIP_E_INVALID;
        }
        try
        {
            return as_module(state)->validate(static_cast<const Contract *>(contract), *in, out,
                                              out_len);
        }
        catch (const std::bad_alloc &)
        {
            as_module(state)->fail("out of memory while reading the stream");
            return XMIP_E_CAPACITY;
        }
        catch (...)
        {
            as_module(state)->fail("an exception reached the boundary");
            return XMIP_E_INTERNAL;
        }
    }

    XmipStatus implies(void *, void *contract, XmipStr key, XmipStr *out)
    {
        const auto *c = static_cast<const Contract *>(contract);
        if (c == nullptr || out == nullptr)
        {
            return XMIP_E_INVALID;
        }
        using namespace std::string_view_literals;
        const std::string_view asked(reinterpret_cast<const char *>(key.ptr), key.len);
        if (asked == "descriptor"sv && !c->descriptor.empty())
        {
            *out = str_of(c->descriptor);
            return XMIP_OK;
        }
        return XMIP_E_NOT_FOUND;
    }

    XmipStr last_error(void *state)
    {
        return as_module(state)->last_error();
    }
    void destroy(void *state)
    {
        delete as_module(state);
    }

    const XmipContractVtable VTABLE{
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
}

extern "C" XMIP_EXPORT XmipStatus xmip_create_module_v1(const XmipHost *host, XmipModule *out)
{
    if (host == nullptr || out == nullptr)
    {
        return XMIP_E_INVALID;
    }
    if (host->abi_version != XMIP_ABI_VERSION)
    {
        return XMIP_E_UNSUPPORTED;
    }
    auto *module = new (std::nothrow) Module();
    if (module == nullptr)
    {
        return XMIP_E_CAPACITY;
    }
    *out = {
        .descriptor =
            {
                .abi_version = XMIP_ABI_VERSION,
                .provider = str_of("core"),
                .module = str_of("contract"),
                .standard = str_of("cpp"),
                .trait_major = 1u,
                .trait_minor = 0u,
                .module_major = 0u,
                .module_minor = 1u,
                .module_patch = 0u,
            },
        .state = module,
        .vtable = &VTABLE,
        .last_error = last_error,
        .destroy = destroy,
    };
    return XMIP_OK;
}
