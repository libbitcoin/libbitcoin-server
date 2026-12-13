const TXID = /^[0-9a-f]{64}$/u;

/** A claim the faucet refused, with the http status and the reason served. */
export class FaucetRefusedError extends Error {
  constructor(
    readonly status: number,
    readonly reason: string
  ) {
    super(`Faucet claim refused ${String(status)}: ${reason}`);
    this.name = 'FaucetRefusedError';
  }
}

/** The native target of the faucet balance. */
export const FAUCET_BALANCE_TARGET = '/v1/faucet?format=json';

/** Satoshis of the faucet: what claims can spend, coinbase not yet mature and deposits not yet confirmed. */
export interface FaucetBalance {
  spendable: number;
  immature: number;
  unconfirmed: number;
}

function isSatoshis(value: unknown): value is number {
  return typeof value === 'number' && Number.isSafeInteger(value) && value >= 0;
}

/** The faucet balance served by the node. */
export function parseFaucetBalance(raw: unknown): FaucetBalance {
  const { spendable, immature, unconfirmed } = (raw ?? {}) as Record<string, unknown>;
  if (!isSatoshis(spendable) || !isSatoshis(immature) || !isSatoshis(unconfirmed))
    throw new TypeError('Invalid faucet balance.');
  return { spendable, immature, unconfirmed };
}

/** The native target that claims a faucet payment to the address. */
export function faucetTarget(address: string): string {
  return `/v1/faucet/${encodeURIComponent(address)}?format=json`;
}

/** Why a claim was refused, for the claimant. */
export function faucetRefusal(error: unknown, cooldownMinutes?: number): string {
  if (!(error instanceof FaucetRefusedError)) return 'The faucet could not be reached.';
  switch (error.reason) {
    case 'faucet_cooldown':
      return cooldownMinutes === undefined
        ? 'Already claimed, try again later.'
        : `Already claimed. One claim per address and client every ${String(cooldownMinutes)} minutes.`;
    case 'faucet_exhausted':
      return 'The faucet has paid its limit for today.';
    case 'faucet_unfunded':
      return 'The faucet is empty.';
    case 'faucet_busy':
      return 'The faucet is paying another claim, try again.';
  }
  switch (error.status) {
    case 400:
      return 'The address was not accepted.';
    case 401:
    case 403:
      return 'Not authorized.';
    case 501:
      return 'The faucet is not enabled.';
  }
  return `The claim failed (HTTP ${String(error.status)}).`;
}

/** Claim a faucet payment to the address, the id of the paying tx. */
export async function claimFaucet(
  baseUrl: string,
  address: string,
  request: typeof fetch = fetch
): Promise<string> {
  // A claim is posted, as it pays: not a request to repeat or prefetch.
  const response = await request(`${baseUrl}${faucetTarget(address)}`, {
    method: 'POST',
    headers: { 'Content-Type': 'text/plain' },
    body: '',
  });
  const text = (await response.text()).trim();
  if (!response.ok) throw new FaucetRefusedError(response.status, text);
  const txid = text.replace(/^"|"$/gu, '');
  if (!TXID.test(txid)) throw new TypeError('Invalid response from the faucet.');
  return txid;
}
