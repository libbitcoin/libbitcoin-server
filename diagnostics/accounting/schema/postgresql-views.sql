-- Views over the proxy tables, for the presentation.
--
--     psql -d accounting -f schema/postgresql-views.sql

-- The intervals in which the proxy was not on the feed.
CREATE OR REPLACE VIEW feed_gap AS
SELECT node, gap_from, gap_to, gap_to - gap_from AS duration
FROM
(
    SELECT node,
        COALESCE(closed_at, alive_at) AS gap_from,
        LEAD(opened_at) OVER (PARTITION BY node ORDER BY opened_at) AS gap_to
    FROM feed_session
) AS session
WHERE gap_to IS NOT NULL;

-- Accepted work per worker and hour. One share of difficulty 1 is 2^32
-- hashes on average.
CREATE OR REPLACE VIEW worker_hour AS
SELECT node, payout, worker,
    date_trunc('hour', share_time) AS hour,
    COUNT(*) AS shares,
    SUM(difficulty) AS work,
    SUM(difficulty) * 4294967296.0 / 3600.0 AS hashrate,
    COUNT(*) FILTER (WHERE is_block) AS blocks
FROM share
GROUP BY node, payout, worker, date_trunc('hour', share_time);

-- Shares and rejections with the session of their rig: the last rig of the
-- rig_id registered in or before their own session.
CREATE OR REPLACE VIEW share_rig AS
SELECT share.*,
(
    SELECT MAX(rig.session) FROM rig
    WHERE rig.node = share.node AND rig.rig_id = share.rig_id
        AND rig.session <= share.session
) AS rig_session
FROM share;

CREATE OR REPLACE VIEW rejection_rig AS
SELECT rejection.*,
(
    SELECT MAX(rig.session) FROM rig
    WHERE rig.node = rejection.node AND rig.rig_id = rejection.rig_id
        AND rig.session <= rejection.session
) AS rig_session
FROM rejection;

-- Rigs with their accepted and rejected totals.
DROP VIEW IF EXISTS rig_total;
CREATE VIEW rig_total AS
SELECT rig.node, rig.session, rig.rig_id, rig.service, rig.transport,
    rig.address, rig.client, rig.connected, rig.deregistered_at,
    rig.deregister_reason,
    COALESCE(accepted.shares, 0) AS shares,
    COALESCE(accepted.work, 0) AS work,
    accepted.last_share,
    COALESCE(rig.rejected_before, 0) + COALESCE(refused.rejections, 0)
        AS rejections
FROM rig
LEFT JOIN
(
    SELECT node, rig_session, rig_id, COUNT(*) AS shares,
        SUM(difficulty) AS work, MAX(share_time) AS last_share
    FROM share_rig
    GROUP BY node, rig_session, rig_id
) AS accepted ON accepted.node = rig.node
    AND accepted.rig_session = rig.session AND accepted.rig_id = rig.rig_id
LEFT JOIN
(
    SELECT node, rig_session, rig_id, COUNT(*) AS rejections
    FROM rejection_rig
    GROUP BY node, rig_session, rig_id
) AS refused ON refused.node = rig.node
    AND refused.rig_session = rig.session AND refused.rig_id = rig.rig_id;
