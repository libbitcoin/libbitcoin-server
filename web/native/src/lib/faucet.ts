import type { WalletEntry, WalletLedger } from '@/lib/wallet';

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

/** Satoshis of the faucet: what claims can spend, coinbase not yet mature,
 * deposits not yet confirmed, and what it paid within the day if served. */
export interface FaucetBalance {
  spendable: number;
  immature: number;
  unconfirmed: number;
  dailyPaid?: number;
}

function isSatoshis(value: unknown): value is number {
  return typeof value === 'number' && Number.isSafeInteger(value) && value >= 0;
}

/** The faucet balance served by the node. */
export function parseFaucetBalance(raw: unknown): FaucetBalance {
  const { spendable, immature, unconfirmed, daily_paid: dailyPaid } = (raw ?? {}) as Record<string, unknown>;
  if (!isSatoshis(spendable) || !isSatoshis(immature) || !isSatoshis(unconfirmed))
    throw new TypeError('Invalid faucet balance.');
  if (dailyPaid !== undefined && !isSatoshis(dailyPaid)) throw new TypeError('Invalid faucet balance.');
  return { spendable, immature, unconfirmed, ...(dailyPaid === undefined ? {} : { dailyPaid }) };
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

/** The satoshis the day still pays: undefined if the day is unlimited or its
 * payments are not served. */
export function dailyRemaining(dailyLimit?: number, dailyPaid?: number): number | undefined {
  return !dailyLimit || dailyPaid === undefined ? undefined : Math.max(0, dailyLimit - dailyPaid);
}

/** The claims of the balance: how many payments of the amount it funds, fees aside. */
export function fundedClaims(spendable: number, amount?: number): number | undefined {
  return amount === undefined || amount <= 0 ? undefined : Math.floor(spendable / amount);
}

/** A claim paid to this browser: the paying tx, the address paid and when (ms). */
export interface PaidClaim {
  txid: string;
  address: string;
  time: number;
}

const CLAIMS_KEY = 'libbitcoinNativeFaucetClaims';
const CLAIMS_KEPT = 10;

function browserStorage(): Storage | null {
  try {
    return (globalThis as { localStorage?: Storage }).localStorage ?? null;
  } catch {
    return null;
  }
}

function isPaidClaim(value: unknown): value is PaidClaim {
  const { txid, address, time } = (value ?? {}) as Record<string, unknown>;
  return typeof txid === 'string' && TXID.test(txid) && typeof address === 'string' && typeof time === 'number';
}

/** The claims a faucet paid to this browser, the latest first. */
export function loadClaims(faucet: string, storage: Storage | null = browserStorage()): PaidClaim[] {
  try {
    const saved: unknown = JSON.parse(storage?.getItem(`${CLAIMS_KEY}.${faucet}`) ?? '[]');
    return Array.isArray(saved) ? saved.filter(isPaidClaim).slice(0, CLAIMS_KEPT) : [];
  } catch {
    return [];
  }
}

/** The claims of this browser with one more, kept for the next visit. */
export function saveClaim(faucet: string, claim: PaidClaim, storage: Storage | null = browserStorage()): PaidClaim[] {
  const claims = [claim, ...loadClaims(faucet, storage)].slice(0, CLAIMS_KEPT);
  try {
    storage?.setItem(`${CLAIMS_KEY}.${faucet}`, JSON.stringify(claims));
  } catch {
    // The claims are a convenience, the faucet pays without them.
  }
  return claims;
}

/** When (ms) the cooldown of the latest claim ends, if the faucet has one. */
export function cooldownEnd(claims: readonly PaidClaim[], cooldownMinutes?: number): number | undefined {
  if (!cooldownMinutes || claims.length === 0) return undefined;
  return Math.max(...claims.map((claim) => claim.time)) + cooldownMinutes * 60_000;
}

/** A span of milliseconds as minutes and seconds. */
export function formatCountdown(milliseconds: number): string {
  const seconds = Math.max(0, Math.ceil(milliseconds / 1000));
  return `${String(Math.floor(seconds / 60))}:${String(seconds % 60).padStart(2, '0')}`;
}

/** What a tx is to the faucet: a payment of a claim, a block reward or a deposit. */
export type FaucetKind = 'paid' | 'mined' | 'deposit';

/** A tx that spends coins of the faucet pays a claim, as only the faucet holds its key. */
export function faucetKind({ tx }: WalletEntry): FaucetKind {
  return tx.inputs.length > 0 ? 'paid' : tx.coinbase ? 'mined' : 'deposit';
}

const DAY_SECONDS = 86_400;

/** The payments of the faucet and the satoshis they took (fees included), in
 * all and within the day to a time (seconds), when it last paid, and the
 * satoshis it received. */
export interface FaucetTotals {
  payments: number;
  paid: number;
  dayPayments: number;
  dayPaid: number;
  latest: number | null;
  received: number;
}

// Whether a tx of an account spends its coins, which only a payment does.
function pays(ledger: WalletLedger, tx: number): boolean {
  return ledger.txs.inStarts[tx + 1] > ledger.txs.inStarts[tx];
}

export function faucetTotals(ledger: WalletLedger, now: number): FaucetTotals {
  const { txs } = ledger;
  const totals: FaucetTotals = { payments: 0, paid: 0, dayPayments: 0, dayPaid: 0, latest: null, received: 0 };
  for (let row = 0; row < ledger.length; row++) {
    const tx = ledger.txAt(row);
    if (!pays(ledger, tx)) {
      totals.received += txs.amounts[tx];
      continue;
    }
    const time = txs.times[tx];
    totals.payments++;
    totals.paid -= txs.amounts[tx];
    if (time > 0 && time > (totals.latest ?? 0)) totals.latest = time;
    if (time > now - DAY_SECONDS) {
      totals.dayPayments++;
      totals.dayPaid -= txs.amounts[tx];
    }
  }
  return totals;
}

/** The latest txs of the faucet that pay claims, or those that fund it. */
export function faucetEntries(ledger: WalletLedger, paid: boolean, limit: number): WalletEntry[] {
  const entries: WalletEntry[] = [];
  for (let row = 0; row < ledger.length && entries.length < limit; row++)
    if (pays(ledger, ledger.txAt(row)) === paid) entries.push(ledger.entry(row));
  return entries;
}
