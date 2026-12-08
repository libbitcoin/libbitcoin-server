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
#ifndef LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_SUBMIT_IPP
#define LIBBITCOIN_SERVER_PROTOCOLS_PROTOCOL_SUBMIT_IPP

#include <bitcoin/server/define.hpp>

namespace libbitcoin {
namespace server {

#define TEMPLATE template <typename Base>
#define CLASS protocol_submit<Base>

BC_PUSH_WARNING(NO_THROW_IN_NOEXCEPT)
BC_PUSH_WARNING(SMART_PTR_NOT_NEEDED)
BC_PUSH_WARNING(NO_VALUE_OR_CONST_REF_SHARED_PTR)

// Start.
// ----------------------------------------------------------------------------

TEMPLATE
void CLASS::start() NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace std::placeholders;

    if (this->started())
        return;

    this->subscribe_chase(
        this->template bind<CLASS>(&CLASS::handle_chase,
            _1, _2));

    base::start();
}

TEMPLATE
void CLASS::stopping(const code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    this->unsubscribe_chase();
    submit_->clear_submitted();
    base::stopping(ec);
}

// Submit.
// ----------------------------------------------------------------------------

TEMPLATE
void CLASS::submit_block(const header_cptr& header, const block_cptr& block,
    bool milestone, const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace std::placeholders;
    using namespace database;

    const auto& query = this->archive();
    const auto hash = header->hash();
    const auto link = query.to_header(hash);
    if (!link.is_terminal())
    {
        const auto state = query.get_block_state(link);
        if (is_associated(state))
        {
            const auto confirmed = query.is_confirmed_block(link);
            const auto valid = is_validated(state) || confirmed;
            const auto duplicate = valid ? submission::duplicate :
                submission::duplicate_inconclusive;

            const auto invalid = is_unconfirmable(state);
            const auto outcome = invalid ? submission::duplicate_invalid :
                duplicate;

            handle_submitted(hash, outcome, {});
            return;
        }

        if (is_unconfirmable(state))
        {
            handle_submitted(hash, submission::duplicate_invalid, {});
            return;
        }
    }

    this->organize_submitted(header, block, milestone,
        this->template bind<CLASS>(&CLASS::handle_organize_block,
            _1, _2, hash, gate));
}

TEMPLATE
void CLASS::handle_organize_block(const code& ec, size_t,
    const system::hash_digest& hash, const gate_t::ptr& gate) NOEXCEPT
{
    if (this->stopped())
        return;

    POST(do_organize_block, ec, hash, gate);
}

// A block is archived with its header, so a weak branch is archived or not.
TEMPLATE
void CLASS::do_organize_block(const code& ec, const system::hash_digest& hash,
    const gate_t::ptr& gate) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace system::error;
    using namespace database;

    if (this->stopped())
        return;

    // An unknown header is unconfirmable only by its parent.
    if (ec == database::error::block_unconfirmable)
    {
        handle_submitted(hash, submission::bad_parent, ec);
        return;
    }

    if (ec && (ec != node::error::duplicate_header))
    {
        const auto invalid = block_error_category::contains(ec) ||
            (ec == node::error::orphan_header);

        const auto outcome = invalid ? submission::rejected :
            submission::failed;

        handle_submitted(hash, outcome, ec);
        return;
    }

    // A block off the candidate chain is not awaited.
    const auto& query = this->archive();
    const auto link = query.to_header(hash);
    if (link.is_terminal() || !query.is_candidate_header(link))
    {
        handle_submitted(hash, submission::inconclusive, {});
        return;
    }

    // Validation may have completed before the block is held.
    const auto state = query.get_block_state(link);
    if (is_unconfirmable(state))
    {
        handle_submitted(hash, submission::rejected, {});
        return;
    }

    if (is_confirmable(state) || query.is_confirmed_block(link))
    {
        handle_submitted(hash, submission::accepted, {});
        return;
    }

    if (!submit_->set_submitted(link, hash, gate))
        handle_submitted(hash, submission::duplicate_inconclusive, {});
}

// Events.
// ----------------------------------------------------------------------------

TEMPLATE
bool CLASS::handle_chase(const code& ec, node::event_value value) NOEXCEPT
{
    // Do not pass ec to stopped, it is not a call status.
    if (this->stopped())
        return false;

    switch (node::to_chase(value))
    {
        case node::chase::regressed:
        case node::chase::disorganized:
        case node::chase::unvalid:
        case node::chase::confirmable:
        case node::chase::unconfirmable:
        {
            POST(do_submitted, ec, value);
            break;
        }
        default:
        {
            break;
        }
    }

    return true;
}

// A submitted block leaving the candidate chain unconfirmed is inconclusive.
TEMPLATE
void CLASS::do_submitted(const code& ec, node::event_value value) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    using namespace node;

    if (this->stopped() || !submit_->has_submitted())
        return;

    switch (to_chase(value))
    {
        case chase::confirmable:
        {
            const auto link = to_payload<chase::confirmable>(value).link;
            complete(link, submission::accepted, {});
            break;
        }
        case chase::unvalid:
        {
            const auto link = to_payload<chase::unvalid>(value).link;
            complete(link, submission::rejected, ec);
            break;
        }
        case chase::unconfirmable:
        {
            const auto link = to_payload<chase::unconfirmable>(value).link;
            complete(link, submission::rejected, ec);
            break;
        }
        default:
        {
            for (const auto& link: submit_->get_submitted())
                if (!this->archive().is_candidate_header(link))
                    complete(link, submission::inconclusive, {});

            break;
        }
    }
}

TEMPLATE
void CLASS::complete(const database::header_link& link, submission outcome,
    const code& ec) NOEXCEPT
{
    BC_ASSERT(this->stranded());
    const auto entry = submit_->take_submitted(link);
    if (!entry)
        return;

    handle_submitted(entry->hash, outcome, ec);
}

BC_POP_WARNING()
BC_POP_WARNING()
BC_POP_WARNING()

#undef CLASS
#undef TEMPLATE

} // namespace server
} // namespace libbitcoin

#endif
