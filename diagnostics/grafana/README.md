# Grafana dashboard

A Grafana dashboard of the metrics that bs serves on its admin interface
(`/v1/metrics`, see the [admin interface](https://libbitcoin.org/interfaces/admin.html#metrics)).
It shows chain, tx pool, network, mining, and store and process statistics of
one node.

| File | Content |
| ---- | ------- |
| `bs.json` | Dashboard, for import into Grafana |
| `prometheus.yml` | Prometheus scrape configuration for bs |
| `check-metrics.py` | Check that a node serves every metric the dashboard queries |

## Setup

1. Enable metrics in the bs configuration:

        [metrics]
        enable = true

2. Scrape the node's admin binding with Prometheus. `prometheus.yml` scrapes
   `localhost:8080`, the mainnet default. The dashboard does not select between
   nodes, so scrape only one.

3. Import `bs.json` in Grafana (Dashboards, New, Import) and select the
   Prometheus data source.

   For file provisioning, place `bs.json` in a directory named by a dashboard
   provider. The dashboard then uses the default Prometheus data source.

## Metric names

The dashboard queries metrics by name, so a renamed metric shows as
"No data" without an error. After a change to the metrics, check the
dashboard against a running node:

    python3 check-metrics.py http://localhost:8080

It prints each queried metric that the node does not serve, and exits
nonzero if there is any.
