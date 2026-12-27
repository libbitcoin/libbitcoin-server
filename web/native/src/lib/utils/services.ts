import type { AdvertisedService, BlockchainClientConfiguration } from '@/lib/api/client';

// The services the web miner can mine.
const MINING_SERVICES = ['stratum_v1', 'stratum_v2', 'stratum_sl', 'bitcoind', 'btcd'];

// The first advertised url of the service with the scheme of the page, as a
// websocket url (ws on an http port, wss on an https port).
export function serviceSocketUrl(
  service: AdvertisedService | undefined,
  protocol: string = globalThis.location?.protocol ?? 'http:'
): string | undefined {
  const scheme = protocol === 'https:' ? 'https://' : 'http://';
  const url = service?.advertise.find((value) => value.toLowerCase().startsWith(scheme));
  return url && url.replace(/^http/i, 'ws');
}

// Whether a mining service is advertised with the scheme of the page.
export function hasMiningService(server: BlockchainClientConfiguration['server'] | undefined, protocol?: string): boolean {
  return MINING_SERVICES.some((name) => serviceSocketUrl(server?.[name], protocol) !== undefined);
}
