import { useSyncExternalStore } from 'react';
import { formatTimestamp } from '@/lib/utils/format';
import { coinUnit } from '@/lib/wallet';

export const CURRENCIES = ['USD', 'EUR', 'GBP', 'CAD', 'CHF', 'AUD', 'JPY'] as const;
export type Currency = (typeof CURRENCIES)[number];
export type PricedCoin = 'BTC' | 'LTC';

/** A public source of the last price of a coin, requested by the browser. */
export interface PriceSource {
  name: string;
  /** The currencies the source quotes each coin in. */
  markets: Partial<Record<PricedCoin, readonly Currency[]>>;
  url: (coin: PricedCoin, currency: Currency) => string;
  /** The price in a response of the source, undefined where it has none. */
  parse: (body: unknown, currency: Currency) => number | undefined;
}

/** The price of one coin, as the median of the sources that answered. */
export interface Price {
  coin: PricedCoin;
  currency: Currency;
  price: number;
  /** Unix seconds at which the sources were requested. */
  time: number;
  sources: string[];
  /** The price each of the sources answered with, in their order. */
  quotes: number[];
  /** The sources asked that gave no price. */
  missing: string[];
}

export const PRICE_REFRESH_MS = 5 * 60 * 1000;
const SOURCE_TIMEOUT_MS = 8000;
const SATOSHIS_PER_COIN = 100_000_000;
const STORAGE_KEY = 'libbitcoinPriceCurrency';
const CHANGE_EVENT = 'libbitcoin-price-currency-change';

const field = (body: unknown, key: string): unknown =>
  typeof body === 'object' && body !== null ? (body as Record<string, unknown>)[key] : undefined;

// A price as a source states it, a number or a decimal string.
function positive(value: unknown): number | undefined {
  const price = typeof value === 'string' && value !== '' ? Number(value) : value;
  return typeof price === 'number' && Number.isFinite(price) && price > 0 ? price : undefined;
}

// Each source answers a request of another origin, and none takes a key.
export const PRICE_SOURCES: readonly PriceSource[] = [
  {
    name: 'Kraken',
    markets: { BTC: CURRENCIES, LTC: ['USD', 'EUR', 'GBP', 'JPY'] },
    url: (coin, currency) => `https://api.kraken.com/0/public/Ticker?pair=${coin === 'BTC' ? 'XBT' : coin}${currency}`,
    // The result is keyed by a pair name that differs from the one requested.
    parse: (body) => {
      const result = field(body, 'result');
      const ticker: unknown = typeof result === 'object' && result !== null ? Object.values(result)[0] : undefined;
      const last = field(ticker, 'c');
      return Array.isArray(last) ? positive(last[0]) : undefined;
    },
  },
  {
    name: 'Coinbase',
    markets: { BTC: ['USD', 'EUR', 'GBP'], LTC: ['USD', 'EUR', 'GBP'] },
    url: (coin, currency) => `https://api.exchange.coinbase.com/products/${coin}-${currency}/ticker`,
    parse: (body) => positive(field(body, 'price')),
  },
  {
    name: 'Gemini',
    markets: { BTC: ['USD'] },
    url: (coin, currency) => `https://api.gemini.com/v1/pubticker/${coin.toLowerCase()}${currency.toLowerCase()}`,
    parse: (body) => positive(field(body, 'last')),
  },
  {
    name: 'Bitvavo',
    markets: { BTC: ['EUR'], LTC: ['EUR'] },
    url: (coin, currency) => `https://api.bitvavo.com/v2/ticker/price?market=${coin}-${currency}`,
    parse: (body) => positive(field(body, 'price')),
  },
  {
    name: 'Blockchain.com',
    markets: { BTC: CURRENCIES },
    url: () => 'https://blockchain.info/ticker',
    parse: (body, currency) => positive(field(field(body, currency), 'last')),
  },
];

/** The sources that quote the coin in the currency. */
export function priceSources(coin: PricedCoin, currency: Currency, sources = PRICE_SOURCES): PriceSource[] {
  return sources.filter((source) => source.markets[coin]?.includes(currency));
}

/** The coin a price applies to, null for a coin of a test network. */
export function pricedCoin(coin: string, network: string | undefined): PricedCoin | null {
  const unit = coinUnit(coin, network);
  return unit === 'BTC' || unit === 'LTC' ? unit : null;
}

export function median(values: readonly number[]): number | undefined {
  if (values.length === 0) return undefined;
  const sorted = [...values].sort((a, b) => a - b);
  const middle = sorted.length >> 1;
  return sorted.length % 2 === 1 ? sorted[middle] : (sorted[middle - 1] + sorted[middle]) / 2;
}

async function requestSource(
  source: PriceSource,
  coin: PricedCoin,
  currency: Currency,
  request: typeof fetch
): Promise<number | undefined> {
  try {
    const response = await request(source.url(coin, currency), { signal: AbortSignal.timeout(SOURCE_TIMEOUT_MS) });
    return response.ok ? source.parse(await response.json(), currency) : undefined;
  } catch {
    return undefined;
  }
}

/** The median price over the sources that answer, null where none does. */
export async function requestPrice(
  coin: PricedCoin,
  currency: Currency,
  request: typeof fetch = fetch,
  sources = PRICE_SOURCES
): Promise<Price | null> {
  const time = Math.floor(Date.now() / 1000);
  const asked = priceSources(coin, currency, sources);
  const answers = await Promise.all(asked.map((source) => requestSource(source, coin, currency, request)));
  const answered = asked.filter((_, index) => answers[index] !== undefined);
  const quotes = answers.filter((answer) => answer !== undefined);
  const price = median(quotes);
  const missing = asked.filter((_, index) => answers[index] === undefined).map((source) => source.name);
  return price === undefined
    ? null
    : { coin, currency, price, time, sources: answered.map((source) => source.name), quotes, missing };
}

/** An amount of satoshis at the price, in the format of its currency. */
export function formatFiat(satoshis: number, price: Price): string {
  const value = (satoshis / SATOSHIS_PER_COIN) * price.price;
  return new Intl.NumberFormat(undefined, { style: 'currency', currency: price.currency }).format(value);
}

/** The price of one coin, in the format of its currency. */
export function formatPrice(price: Price): string {
  return formatFiat(SATOSHIS_PER_COIN, price);
}

// The sources are asked by the browser, so each sees its network address.
const REQUESTER = 'Requested by this browser, not by the node.';

/** Each source of a price and its answer, as the title of the price itself. */
export function priceSourcesTitle(price: Price): string {
  const at = (quote: number) => formatPrice({ ...price, price: quote });
  return [
    `${price.coin} in ${price.currency}, the median of ${String(price.sources.length)} at ${formatTimestamp(price.time)}:`,
    ...price.sources.map((source, index) => `${source}: ${at(price.quotes[index])}`),
    ...price.missing.map((source) => `${source}: no answer`),
    REQUESTER,
  ].join('\n');
}

/** The sources of a price none of which answered, as of a time in seconds. */
export function priceFailureTitle(coin: PricedCoin, currency: Currency, time: number): string {
  const names = priceSources(coin, currency).map((source) => source.name);
  return [`No answer from ${names.join(', ')} at ${formatTimestamp(time)}.`, REQUESTER].join('\n');
}

/** The currency prices are shown in, null where they are off. */
export function parseCurrency(value: unknown): Currency | null {
  return CURRENCIES.find((currency) => currency === value) ?? null;
}

function readCurrency(): Currency | null {
  try {
    return parseCurrency(localStorage.getItem(STORAGE_KEY));
  } catch {
    return null;
  }
}

let selected: Currency | null | undefined;

function getCurrency(): Currency | null {
  selected ??= readCurrency();
  return selected;
}

function announce(currency: Currency | null): void {
  selected = currency;
  globalThis.dispatchEvent(new Event(CHANGE_EVENT));
}

/** Show prices in the currency, or turn them off with any other value. */
export function setPriceCurrency(value: string): void {
  const currency = parseCurrency(value);
  try {
    if (currency) localStorage.setItem(STORAGE_KEY, currency);
    else localStorage.removeItem(STORAGE_KEY);
  } catch {
    // The choice still holds for this page when storage is unavailable.
  }
  announce(currency);
}

function onStorage(event: StorageEvent): void {
  if (event.key !== null && event.key !== STORAGE_KEY) return;
  announce(readCurrency());
}

function subscribe(listener: () => void): () => void {
  globalThis.addEventListener(CHANGE_EVENT, listener);
  globalThis.addEventListener('storage', onStorage);
  return () => {
    globalThis.removeEventListener(CHANGE_EVENT, listener);
    globalThis.removeEventListener('storage', onStorage);
  };
}

export function usePriceCurrency(): Currency | null {
  return useSyncExternalStore(subscribe, getCurrency, () => null);
}
