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
| `statsd-mapping.yml` | statsd_exporter mapping of the names bs sends over statsd |
| `prometheus-statsd.yml` | Prometheus scrape configuration for a statsd_exporter |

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

## Statsd

bs also pushes its metrics to the statsd clients of its configuration.
Grafana does not receive statsd, so a collector takes the datagrams and
serves them to Prometheus. With the Prometheus
[statsd_exporter](https://github.com/prometheus/statsd_exporter) the
dashboard works on the pushed metrics as it does on the scraped ones. Use
this where Prometheus cannot reach the admin binding of the node.

1. Send to the exporter in the bs configuration:

        [metrics]
        enable = true
        [statsd]
        client = 127.0.0.1:8125

2. Run the exporter with the mapping, which restores the names and labels
   of `/v1/metrics`:

        statsd_exporter --statsd.mapping-config=statsd-mapping.yml \
            --statsd.listen-udp=127.0.0.1:8125 --statsd.listen-tcp= \
            --web.listen-address=127.0.0.1:9102

3. Scrape the exporter with `prometheus-statsd.yml` in place of
   `prometheus.yml`, and import `bs.json` as above.

The pushed metrics differ from the scraped ones:

- Histogram buckets are not sent, so panels of percentiles and distributions
  show "No data". Sums and counts are sent.
- A counter is sent as its increase, which the exporter adds up. Its total
  counts from the start of the exporter, and misses any datagram lost.
- Values change once per `[statsd] interval_seconds`, 60 by default.

A new metric family with labels needs an entry in `statsd-mapping.yml`. The
exporter counts names without one in `statsd_exporter_events_unmapped_total`.

## Metric names

The dashboard queries metrics by name, so a renamed metric shows as
"No data" without an error. After a change to the metrics, check the
dashboard against a running node:

    python3 check-metrics.py http://localhost:8080

It prints each queried metric that the node does not serve, and exits
nonzero if there is any.
