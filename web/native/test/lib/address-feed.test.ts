import { expect, test } from 'vitest';
import { addressStopTarget, addressTarget, isAddressNotice } from '@/lib/address-feed';

const hash = 'aa'.repeat(32);
const other = 'bb'.repeat(32);

test('address_feed__targets__subscribe_and_stop', () => {
  expect([addressTarget(hash, true), addressTarget(hash, false), addressStopTarget(hash)]).toEqual([`/v1/address/${hash}/subscribe?format=json`, `/v1/address/${hash}/subscribe?format=json&turbo=false`, `/v1/address/${hash}/subscribe?stop=true`]);
});

test('address_feed__notice__address__true', () => {
  expect(isAddressNotice(JSON.stringify({ notify: 'address', data: { address: hash, outpoints: [], removed: [] } }), hash)).toBe(true);
});

test('address_feed__notice__other_address__false', () => {
  expect(isAddressNotice(JSON.stringify({ notify: 'address', data: { address: other, outpoints: [], removed: [] } }), hash)).toBe(false);
});

test('address_feed__notice__other_notification__false', () => {
  expect(isAddressNotice(JSON.stringify({ notify: 'output', data: { address: hash } }), hash)).toBe(false);
});

test('address_feed__notice__response__false', () => {
  expect([isAddressNotice('[]', hash), isAddressNotice('', hash), isAddressNotice('Not Found', hash)]).toEqual([false, false, false]);
});
