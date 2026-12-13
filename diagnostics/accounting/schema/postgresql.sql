-- Tables of the accounting proxy. The proxy only inserts and updates, the
-- schema is created once, by hand:
--
--     psql -d accounting -f schema/postgresql.sql
--
-- Every time is UTC. There are no foreign keys: the feed has no replay, so a
-- share may belong to a rig that registered while the proxy was down.
--
-- The node numbers rigs and shares from zero again when it restarts. A row
-- of a rig, share or rejection is therefore keyed by its session, the
-- feed_session.opened_at of the connection on which it arrived. A share
-- belongs to the last rig of its rig_id registered in or before its session,
-- as the proxy may reconnect while the node keeps running.

-- One row per mining rig of a connection.
CREATE TABLE rig
(
    node                TEXT NOT NULL,
    session             TIMESTAMP NOT NULL,
    rig_id              BIGINT NOT NULL,
    service             TEXT,
    transport           TEXT,
    address             TEXT,
    client              TEXT,
    extranonce          TEXT,
    connected           TIMESTAMP,
    rejected_before     BIGINT,
    registered_at       TIMESTAMP,
    deregistered_at     TIMESTAMP,
    deregister_reason   TEXT,
    PRIMARY KEY (node, session, rig_id)
);

CREATE INDEX rig_id ON rig (node, rig_id, session);

-- One row per accepted share. A share that is a block has is_block set.
-- The payout is the script hash of the address the worker's account is, zero
-- where its account is a name. Workers of one payout are one account, a
-- worker is told from another by payout and worker together.
CREATE TABLE share
(
    node                TEXT NOT NULL,
    session             TIMESTAMP NOT NULL,
    share_id            BIGINT NOT NULL,
    rig_id              BIGINT NOT NULL,
    worker              TEXT NOT NULL,
    payout              TEXT NOT NULL,
    share_time          TIMESTAMP NOT NULL,
    height              BIGINT NOT NULL,
    target              BIGINT NOT NULL,
    difficulty          DOUBLE PRECISION NOT NULL,
    miner_built         BOOLEAN NOT NULL,
    pool_paid           BOOLEAN NOT NULL,
    is_block            BOOLEAN NOT NULL,
    hash                TEXT NOT NULL,
    PRIMARY KEY (node, session, share_id)
);

CREATE INDEX share_time ON share (node, share_time);
CREATE INDEX share_worker ON share (node, payout, worker, share_time);

-- One row per rejected share of a registered rig. The feed gives a rejection
-- no time, received_at is when the proxy read it.
CREATE TABLE rejection
(
    node                TEXT NOT NULL,
    session             TIMESTAMP NOT NULL,
    rig_id              BIGINT NOT NULL,
    rejected_count      BIGINT NOT NULL,
    worker              TEXT NOT NULL,
    payout              TEXT NOT NULL,
    reason              TEXT NOT NULL,
    received_at         TIMESTAMP NOT NULL,
    PRIMARY KEY (node, session, rig_id, rejected_count)
);

CREATE INDEX rejection_time ON rejection (node, received_at);

-- One row per connection of the proxy to the feed. Events between the end of
-- one session (closed_at, or alive_at if the proxy died) and the start of the
-- next are missing.
CREATE TABLE feed_session
(
    node                TEXT NOT NULL,
    opened_at           TIMESTAMP NOT NULL,
    alive_at            TIMESTAMP NOT NULL,
    closed_at           TIMESTAMP,
    close_reason        TEXT,
    events              BIGINT NOT NULL,
    PRIMARY KEY (node, opened_at)
);
