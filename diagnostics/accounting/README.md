# Mining accounting

A backend for the accounting feed of bs: a proxy that writes the events of
the mining pool to a database, the table definitions for PostgreSQL, and a
Grafana dashboard of the result.

```
bs [accounting] ── ws/wss ──> proxy ── ODBC ──> database ──> Grafana
```

| File | Content |
| ---- | ------- |
| `bs_accounting/` | The proxy (`bs-accounting-proxy`) |
| `proxy.example.toml` | Proxy configuration: feed, node label, ODBC connection |
| `schema/postgresql.sql` | Tables |
| `schema/postgresql-views.sql` | Views: feed gaps, work per worker and hour, rig totals |
| `grafana/datasource.yml` | Grafana provisioning of the database, read only |
| `grafana/accounting.json` | Dashboard, for import into Grafana |
| `tests/` | Tests of the rows the proxy writes |

## Feed

With `[accounting]` configured, bs pushes the events of its mining pool over
websocket: `registered` and `deregistered` (a mining rig of a connection),
`accepted` (a share), `found` (a share that is a block) and
`rejected`. The service takes no request and has no snapshot or replay: an
event is sent once, to the sockets open when it happens.

```ini
[accounting]
bind = 127.0.0.1:9180
connections = 10
```

## Proxy

One proxy reads one feed and writes each event as a row, in batches. It uses
only `INSERT` and `UPDATE` with parameters through ODBC, so any database with
an ODBC driver can take the rows. The table definitions are per database.

- It reconnects to the feed and to the database on its own. While the
  database is unreachable it retains events in memory (`[batch] retained`)
  and writes them when it is back.
- A row that is already there is skipped, so a batch is safe to write twice.
- It stops on SIGINT or SIGTERM, after writing what is pending.
- A `wss://` feed is TLS 1.3 and verified against `[feed] ca`.

## Database

| Table | Key | Content |
| ----- | --- | ------- |
| `rig` | `node, session, rig_id` | A mining rig: service, transport, address, client, times |
| `share` | `node, session, share_id` | An accepted share: worker, payout, time, height, target, difficulty, hash, whether a block |
| `rejection` | `node, session, rig_id, rejected_count` | A rejected share: worker, payout, reason |
| `feed_session` | `node, opened_at` | A connection of the proxy to the feed |

- `node` is the label configured in the proxy, so several nodes share one
  database, one proxy each.
- `session` is the `feed_session.opened_at` of the connection on which the
  row arrived. bs numbers rigs and shares from zero again when it restarts,
  which ends the session, so the numbers are unique within one.
- `payout` is the script hash of the address a worker's account is, zero
  where its account is a name. A worker is told from another by `payout` and
  `worker` together.
- The work of a share is its `difficulty`: one share of difficulty 1 is 2^32
  hashes on average.
- `feed_session` shows where data is missing: events between the end of one
  session and the start of the next were not read (view `feed_gap`).
- `rejected` and `deregistered` events carry no time. Their rows have the
  time the proxy read them.

## Setup

1. Install the proxy. `pyodbc` needs the unixODBC library and the ODBC driver
   of the database (Ubuntu: `libodbc2`, `libodbcinst2`, `odbc-postgresql`).

        python3 -m venv venv
        venv/bin/pip install -e .

2. Create the database objects.

        psql -d accounting -f schema/postgresql.sql
        psql -d accounting -f schema/postgresql-views.sql

3. Copy `proxy.example.toml`, set the feed, the node label and the ODBC
   connection string, and run the proxy.

        venv/bin/bs-accounting-proxy proxy.toml

4. Place `grafana/datasource.yml` in the `datasources` directory of Grafana's
   provisioning, with the password of a database role that may only read,
   and import `grafana/accounting.json`.

The dashboard shows shares, work and hash rate by worker, each worker's part
of the work, rejections by reason, rigs, blocks found, and the sessions of
the proxy, with the gaps of the feed marked on the charts.

## Limits

The rows are what the feed carries. Paying miners from them needs more:

- **The address of a payout.** The feed identifies an address account by its
  script hash only, from which the address cannot be derived.
- **The value and fate of a block.** A `found` event has the hash and height
  of the block, not its reward, and not whether it stayed confirmed. Both
  are queried from the node by the hash (`share.hash` where `is_block`).
- **Every share.** A share accepted while the proxy is not on the feed is
  not credited: the feed has no replay. The gap is recorded, the shares are
  not.
- **Payments.** What was paid to whom is not part of this backend.

## Tests

    venv/bin/pip install -e ".[test]"
    venv/bin/python -m pytest

The tests write through `sqlite3` in memory, which takes the same statements
and the PostgreSQL table definitions.
