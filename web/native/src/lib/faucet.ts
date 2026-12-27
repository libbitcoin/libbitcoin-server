import type { FaucetState } from '@/lib/api/client';
import type { SocketReply } from '@/lib/api/request-pool';
import type { WalletEntry, WalletLedger } from '@/lib/wallet';

const TXID = /^[0-9a-f]{64}$/u;

/** The native target of the faucet: read for its state, posted an address for a payment. */
export const FAUCET_TARGET = '/v1/faucet?format=json';

/** Claim a faucet payment to the address, the id of the paying tx. */
export async function claimFaucet(
  address: string,
  ask: (target: string) => Promise<SocketReply>
): Promise<string> {
  const reply = await ask(`${FAUCET_TARGET}\n${address}`);
  const text = typeof reply === 'string' ? reply.trim() : '';
  const txid = text.replace(/^"|"$/gu, '');
  if (!TXID.test(txid)) throw new Error(text || 'Invalid response from the faucet.');
  return txid;
}

const isCount = (value: unknown): value is number => typeof value === 'number' && value >= 0;

/** The funds of the faucet and the limits of this client. */
export async function readFaucetState(ask: (target: string) => Promise<SocketReply>): Promise<FaucetState> {
  const reply = await ask(FAUCET_TARGET);
  const state = JSON.parse(typeof reply === 'string' ? reply : 'null') as Record<string, unknown> | null;
  const { spendable, next_claim_seconds: next, daily_remaining: remaining, daily_reset_seconds: reset } = state ?? {};
  if (!isCount(spendable) || !isCount(next)) throw new Error('Invalid response from the faucet.');
  return {
    spendable,
    nextClaimSeconds: next,
    dailyRemaining: isCount(remaining) ? remaining : null,
    dailyResetSeconds: isCount(reset) ? reset : null,
  };
}

/** Seconds until the limits of the faucet allow this client a claim of the amount. */
export function claimWait(state: FaucetState, amount = 0): number {
  const exhausted = state.dailyRemaining !== null && state.dailyRemaining < amount;
  return Math.max(state.nextClaimSeconds, exhausted ? (state.dailyResetSeconds ?? 0) : 0);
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

/** A span of milliseconds as minutes and seconds, with hours if any. */
export function formatCountdown(milliseconds: number): string {
  const seconds = Math.max(0, Math.ceil(milliseconds / 1000));
  const hours = Math.floor(seconds / 3600);
  const minutes = String(Math.floor(seconds / 60) % 60);
  const rest = String(seconds % 60).padStart(2, '0');
  return hours > 0 ? `${String(hours)}:${minutes.padStart(2, '0')}:${rest}` : `${minutes}:${rest}`;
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
