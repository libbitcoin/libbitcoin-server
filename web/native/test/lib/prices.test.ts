import { describe, expect, it } from 'vitest';
import {
  CURRENCIES,
  PRICE_SOURCES,
  formatFiat,
  formatPrice,
  median,
  parseCurrency,
  priceFailureTitle,
  pricedCoin,
  priceSourcesTitle,
  priceSources,
  requestPrice,
  type Price,
  type PriceSource,
} from '@/lib/prices';

const source = (name: string) => PRICE_SOURCES.find((item) => item.name === name) as PriceSource;

// Responses of the sources, as recorded on 2026-12-27 and shortened.
const KRAKEN = {
  error: [],
  result: { XXBTZEUR: { a: ['46541.50000', '1', '1.000'], b: ['46540.20000', '1', '1.000'], c: ['46566.50000', '0.00424000'] } },
};
const COINBASE = { ask: '49765.57', bid: '49765.56', price: '49765.57', size: '0.00050235' };
const GEMINI = { bid: '49779.78000', ask: '49779.79000', last: '49779.79000' };
const BITVAVO = { market: 'BTC-EUR', price: '46563' };
const BLOCKCHAIN = { EUR: { '15m': 46056.7, last: 46056.7, symbol: 'EUR' }, USD: { last: 49284.86 } };

const answer = (body: unknown, ok = true) => Promise.resolve({ ok, json: () => Promise.resolve(body) } as Response);

const price: Price = { coin: 'BTC', currency: 'USD', price: 50000, time: 1798408811, sources: ['Kraken'], quotes: [50000], missing: [] };

describe('price sources', () => {
  it('reads the last price of each source', () => {
    expect(source('Kraken').parse(KRAKEN, 'EUR')).toBe(46566.5);
    expect(source('Coinbase').parse(COINBASE, 'USD')).toBe(49765.57);
    expect(source('Gemini').parse(GEMINI, 'USD')).toBe(49779.79);
    expect(source('Bitvavo').parse(BITVAVO, 'EUR')).toBe(46563);
    expect(source('Blockchain.com').parse(BLOCKCHAIN, 'EUR')).toBe(46056.7);
  });

  it('has no price in a response without one', () => {
    for (const item of PRICE_SOURCES) {
      expect(item.parse({}, 'USD')).toBeUndefined();
      expect(item.parse(null, 'USD')).toBeUndefined();
      expect(item.parse('not found', 'USD')).toBeUndefined();
    }
    expect(source('Kraken').parse({ error: ['EQuery:Unknown asset pair'], result: {} }, 'USD')).toBeUndefined();
    expect(source('Coinbase').parse({ price: '0' }, 'USD')).toBeUndefined();
    expect(source('Coinbase').parse({ price: '' }, 'USD')).toBeUndefined();
    expect(source('Gemini').parse({ last: 'NaN' }, 'USD')).toBeUndefined();
    expect(source('Blockchain.com').parse(BLOCKCHAIN, 'GBP')).toBeUndefined();
  });

  it('names the pair of each source', () => {
    expect(source('Kraken').url('BTC', 'USD')).toBe('https://api.kraken.com/0/public/Ticker?pair=XBTUSD');
    expect(source('Kraken').url('LTC', 'EUR')).toBe('https://api.kraken.com/0/public/Ticker?pair=LTCEUR');
    expect(source('Coinbase').url('BTC', 'GBP')).toBe('https://api.exchange.coinbase.com/products/BTC-GBP/ticker');
    expect(source('Gemini').url('BTC', 'USD')).toBe('https://api.gemini.com/v1/pubticker/btcusd');
    expect(source('Bitvavo').url('LTC', 'EUR')).toBe('https://api.bitvavo.com/v2/ticker/price?market=LTC-EUR');
  });

  it('asks only the sources that quote the pair', () => {
    const names = (coin: 'BTC' | 'LTC', currency: (typeof CURRENCIES)[number]) =>
      priceSources(coin, currency).map((item) => item.name);
    expect(names('BTC', 'USD')).toEqual(['Kraken', 'Coinbase', 'Gemini', 'Blockchain.com']);
    expect(names('BTC', 'EUR')).toEqual(['Kraken', 'Coinbase', 'Bitvavo', 'Blockchain.com']);
    expect(names('BTC', 'JPY')).toEqual(['Kraken', 'Blockchain.com']);
    expect(names('LTC', 'EUR')).toEqual(['Kraken', 'Coinbase', 'Bitvavo']);
    expect(names('LTC', 'CAD')).toEqual([]);
  });

  it('quotes bitcoin in every currency from two sources or more', () => {
    for (const currency of CURRENCIES) {
      expect(priceSources('BTC', currency).length).toBeGreaterThanOrEqual(2);
    }
  });
});

describe('priced coin', () => {
  it('is the coin of a main network only', () => {
    expect(pricedCoin('bitcoin', 'mainnet')).toBe('BTC');
    expect(pricedCoin('litecoin', 'mainnet')).toBe('LTC');
    expect(pricedCoin('bitcoin', 'testnet')).toBeNull();
    expect(pricedCoin('bitcoin', 'regtest')).toBeNull();
    expect(pricedCoin('bitcoin', undefined)).toBeNull();
  });
});

describe('median', () => {
  it('is the middle value, or the mean of the two in the middle', () => {
    expect(median([3, 1, 2])).toBe(2);
    expect(median([4, 1, 3, 2])).toBe(2.5);
    expect(median([7])).toBe(7);
    expect(median([])).toBeUndefined();
  });

  it('is not moved by one source far off', () => {
    expect(median([49765, 49780, 73800])).toBe(49780);
  });
});

describe('requested price', () => {
  const bodies: Record<string, unknown> = {
    'api.kraken.com': KRAKEN,
    'api.exchange.coinbase.com': { price: '46570.00' },
    'api.bitvavo.com': BITVAVO,
    'blockchain.info': BLOCKCHAIN,
  };
  const request = ((url: string) => answer(bodies[new URL(url).host])) as typeof fetch;

  it('is the median of the sources that answer', async () => {
    const result = await requestPrice('BTC', 'EUR', request);
    expect(result?.price).toBe((46563 + 46566.5) / 2);
    expect(result?.sources).toEqual(['Kraken', 'Coinbase', 'Bitvavo', 'Blockchain.com']);
    expect(result?.quotes.length).toBe(4);
    expect(result?.missing).toEqual([]);
    expect(result?.coin).toBe('BTC');
    expect(result?.currency).toBe('EUR');
  });

  it('leaves out a source that fails, refuses or answers without a price', async () => {
    const failing = ((url: string) => {
      const host = new URL(url).host;
      if (host === 'api.kraken.com') return Promise.reject(new TypeError('Failed to fetch'));
      if (host === 'api.exchange.coinbase.com') return answer({ price: '1' }, false);
      if (host === 'api.bitvavo.com') return answer({ errorCode: 205 });
      return answer(BLOCKCHAIN);
    }) as typeof fetch;
    const result = await requestPrice('BTC', 'EUR', failing);
    expect(result?.price).toBe(46056.7);
    expect(result?.sources).toEqual(['Blockchain.com']);
    expect(result?.quotes).toEqual([46056.7]);
    expect(result?.missing).toEqual(['Kraken', 'Coinbase', 'Bitvavo']);
  });

  it('is none where no source answers', async () => {
    const down = (() => Promise.reject(new TypeError('Failed to fetch'))) as typeof fetch;
    expect(await requestPrice('BTC', 'USD', down)).toBeNull();
  });

  it('is none, without a request, where no source quotes the pair', async () => {
    let requests = 0;
    const counting = (() => {
      requests += 1;
      return answer({});
    }) as typeof fetch;
    expect(await requestPrice('LTC', 'CAD', counting)).toBeNull();
    expect(requests).toBe(0);
  });
});

describe('fiat format', () => {
  const digits = (text: string) => text.replace(/[^0-9]/g, '');

  it('values satoshis at the price', () => {
    expect(digits(formatFiat(100_000_000, price))).toBe('5000000');
    expect(digits(formatFiat(1_000, price))).toBe('050');
    expect(digits(formatPrice(price))).toBe('5000000');
  });

  it('has the digits of the currency', () => {
    expect(digits(formatFiat(100_000_000, { ...price, currency: 'JPY', price: 8052375 }))).toBe('8052375');
  });
});

describe('price currency', () => {
  it('is a listed currency, or none', () => {
    expect(parseCurrency('EUR')).toBe('EUR');
    expect(parseCurrency('eur')).toBeNull();
    expect(parseCurrency('XAU')).toBeNull();
    expect(parseCurrency(null)).toBeNull();
    expect(parseCurrency('')).toBeNull();
  });
});

describe('price titles', () => {
  const two: Price = {
    coin: 'BTC',
    currency: 'USD',
    price: 50050,
    time: 1798408811,
    sources: ['Kraken', 'Coinbase'],
    quotes: [50000, 50100],
    missing: ['Gemini'],
  };

  it('lists each source with its answer, and those without one', () => {
    const lines = priceSourcesTitle(two).split('\n');
    expect(lines[0]).toMatch(/^BTC in USD, the median of 2 at /u);
    expect(lines.slice(1, 4)).toEqual([
      `Kraken: ${formatPrice({ ...two, price: 50000 })}`,
      `Coinbase: ${formatPrice({ ...two, price: 50100 })}`,
      'Gemini: no answer',
    ]);
    expect(lines.at(-1)).toBe('Requested by this browser, not by the node.');
  });

  it('names every source of the pair where none answered', () => {
    const lines = priceFailureTitle('BTC', 'USD', 1798408811).split('\n');
    expect(lines[0]).toMatch(/^No answer from Kraken, Coinbase, Gemini, Blockchain\.com at /u);
    expect(lines.at(-1)).toBe('Requested by this browser, not by the node.');
  });
});
