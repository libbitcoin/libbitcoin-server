/**
 * Copyright (c) 2011-2026 libbitcoin developers
 *
 * This file is part of libbitcoin.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
#include <bitcoin/server/error/btcd_error_t.hpp>

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {
namespace error {
namespace btcd {

DEFINE_ERROR_T_MESSAGE_MAP(error)
{
    // general
    { success, "success" },

    // json-rpc
    { invalid_request, "invalid_request" },
    { method_not_found, "method_not_found" },
    { invalid_params, "invalid_params" },
    { internal_error, "internal_error" },
    { parse_error, "parse_error" },

    // application
    { misc_error, "misc_error" },
    { forbidden_by_safe_mode, "forbidden_by_safe_mode" },
    { type_error, "type_error" },
    { wallet_error, "wallet_error" },
    { invalid_address_or_key, "invalid_address_or_key" },
    { wallet_insufficient_funds, "wallet_insufficient_funds" },
    { out_of_memory, "out_of_memory" },
    { invalid_parameter, "invalid_parameter" },
    { client_not_connected, "client_not_connected" },
    { client_in_initial_download, "client_in_initial_download" },
    { wallet_invalid_account_name, "wallet_invalid_account_name" },
    { wallet_keypool_ran_out, "wallet_keypool_ran_out" },
    { wallet_unlock_needed, "wallet_unlock_needed" },
    { wallet_passphrase_incorrect, "wallet_passphrase_incorrect" },
    { wallet_wrong_enc_state, "wallet_wrong_enc_state" },
    { wallet_encryption_failed, "wallet_encryption_failed" },
    { wallet_already_unlocked, "wallet_already_unlocked" },
    { wallet_not_found, "wallet_not_found" },
    { wallet_not_specified, "wallet_not_specified" },
    { database_error, "database_error" },
    { deserialization_error, "deserialization_error" },
    { client_node_already_added, "client_node_already_added" },
    { client_node_not_added, "client_node_not_added" },
    { verify_error, "verify_error" },
    { verify_rejected, "verify_rejected" },
    { verify_already_in_chain, "verify_already_in_chain" },
    { in_warmup, "in_warmup" },
    { client_node_not_connected, "client_node_not_connected" },
    { client_invalid_ip_or_subnet, "client_invalid_ip_or_subnet" },
    { method_deprecated, "method_deprecated" },
    { client_mempool_disabled, "client_mempool_disabled" }
};

DEFINE_ERROR_T_CATEGORY(error, "btcd", "btcd code")

code translate(const code& ec, error_t failure) NOEXCEPT
{
    if (!ec)
        return success;

    if (error_category::contains(ec))
        return ec;

    if (ec == database::error::depth_limited)
        return invalid_parameter;

    if (ec == database::error::table_disabled)
        return unimplemented;

    if (database::error::error_category::contains(ec))
        return internal_error;

    return failure;
}

code parameter_error(const code& ec) NOEXCEPT
{
    return network::error::is_parameter_fault(ec) ? invalid_params : success;
}

struct rejection
{
    std::string_view text;
    error_t code;
};

// btcd reject texts by transaction code, without btcd's interpolated values.
// Chain rule failures are verify_error, mempool policy is verify_rejected.
static const std::unordered_map<system::error::transaction_error_t, rejection>
transaction_rejects
{
    {
        system::error::empty_transaction,
        { "transaction has no inputs", verify_error }
    },
    {
        system::error::previous_output_null,
        { "transaction input refers to previous output that is null", verify_error }
    },
    {
        system::error::spend_overflow,
        {
            "total value of all transaction outputs exceeds max allowed value",
            verify_error
        }
    },
    {
        system::error::coinbase_transaction,
        { "transaction is an invalid coinbase", verify_rejected }
    },
    {
        system::error::transaction_internal_double_spend,
        { "transaction contains duplicate inputs", verify_error }
    },
    {
        system::error::transaction_size_limit,
        { "serialized transaction is too big", verify_error }
    },
    {
        system::error::transaction_legacy_sigop_limit,
        { "sigop cost is too high", verify_rejected }
    },
    {
        system::error::coinbase_maturity,
        { "tried to spend coinbase transaction output", verify_error }
    },
    {
        system::error::spend_exceeds_value,
        {
            "total value of all transaction inputs is less than the amount spent",
            verify_error
        }
    },
    {
        system::error::transaction_sigop_limit,
        { "sigop cost is too high", verify_rejected }
    },
    {
        system::error::absolute_time_locked,
        { "transaction is not finalized", verify_rejected }
    },
    {
        system::error::relative_time_locked,
        { "transaction's sequence locks on inputs not met", verify_rejected }
    },
    {
        system::error::transaction_weight_limit,
        { "weight of transaction is larger than max allowed", verify_rejected }
    }
};

error_t reject(std::string& out, const code& ec) NOEXCEPT
{
    if (ec == node::error::insufficient_fee)
    {
        out = "transaction has fees which is under the required amount";
        return verify_rejected;
    }

    using namespace system::error;
    if (transaction_error_category::contains(ec))
    {
        const auto entry = transaction_rejects.find(
            static_cast<transaction_error_t>(ec.value()));
        if (entry != transaction_rejects.end())
        {
            out = entry->second.text;
            return entry->second.code;
        }
    }

    out = ec.message();
    return verify_rejected;
}

} // namespace btcd
} // namespace error
} // namespace server
} // namespace libbitcoin
