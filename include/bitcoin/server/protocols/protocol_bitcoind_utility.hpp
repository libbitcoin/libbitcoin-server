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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_UTILITY_HPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_BITCOIND_UTILITY_HPP

#include <bitcoin/server/define.hpp>
#include <bitcoin/server/interfaces/interfaces.hpp>
#include <bitcoin/server/protocols/protocol_bitcoind_dispatch.hpp>

namespace libbitcoin {

// The dispatch metaprogramming is isolated to the subgroup translation unit.
extern template class BCS_EXTERN network::rpc::dispatcher<
    server::interface::bitcoind_utility>;

namespace server {

extern template class BCS_EXTERN protocol_bitcoind_dispatch<
    interface::bitcoind_utility>;

class BCS_API protocol_bitcoind_utility
  : public protocol_bitcoind_dispatch<interface::bitcoind_utility>,
    protected network::tracker<protocol_bitcoind_utility>
{
public:
    typedef std::shared_ptr<protocol_bitcoind_utility> ptr;
    using rpc_interface = interface::bitcoind_utility;

    inline protocol_bitcoind_utility(const auto& session,
        const network::channel::ptr& channel,
        const options_t& options) NOEXCEPT
      : protocol_bitcoind_dispatch<rpc_interface>(session, channel, options),
        network::tracker<protocol_bitcoind_utility>(session->log)
    {
    }

    void start() NOEXCEPT override;

protected:
    /// Complete a decodescript model.
    virtual void finish_script(system::json::object& out) const NOEXCEPT;

    /// Complete a validateaddress result of a valid address.
    virtual void finish_validation(
        network::rpc::object_t& out) const NOEXCEPT;

    /// Handlers.
    void handle_decode_script(const code& ec,
        rpc_interface::decode_script, const std::string& hexstring) NOEXCEPT;
    void handle_validate_address(const code& ec,
        rpc_interface::validate_address,
        const std::string& address) NOEXCEPT;
    void handle_create_multisig(const code& ec,
        rpc_interface::create_multisig, double nrequired,
        const network::rpc::array_t& keys,
        const std::string& address_type) NOEXCEPT;
    void handle_derive_addresses(const code& ec,
        rpc_interface::derive_addresses, const std::string& expression,
        const std::optional<network::rpc::value_t>& range) NOEXCEPT;
    void handle_get_descriptor_info(const code& ec,
        rpc_interface::get_descriptor_info,
        const std::string& expression) NOEXCEPT;
    void handle_verify_message(const code& ec,
        rpc_interface::verify_message, const std::string& address,
        const std::string& signature, const std::string& message) NOEXCEPT;
    void handle_get_index_info(const code& ec,
        rpc_interface::get_index_info, const std::string& index_name) NOEXCEPT;
    void handle_estimate_smart_fee(const code& ec,
        rpc_interface::estimate_smart_fee, double conf_target,
        const std::string& estimate_mode,
        const std::optional<network::rpc::object_t>& options) NOEXCEPT;
    void handle_sign_message_with_priv_key(const code& ec,
        rpc_interface::sign_message_with_priv_key) NOEXCEPT;

    /// Estimate completion (node strand to channel strand).
    void handle_estimate(const code& ec, uint64_t fee, size_t target,
        const gate_t::ptr& gate) NOEXCEPT;
    void complete_estimate(const code& ec, uint64_t fee,
        size_t target, const gate_t::ptr& gate) NOEXCEPT;
};

} // namespace server
} // namespace libbitcoin

#endif
