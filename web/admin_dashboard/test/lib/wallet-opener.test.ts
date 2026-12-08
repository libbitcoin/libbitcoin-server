import { expect, test } from 'vitest';
import { WALLET_ACCOUNTS, WALLET_READY, walletAnswer } from '@/lib/wallet-opener';

test('wallet_opener__wallet_answer__ready__accounts', () => {
  expect(walletAnswer({ type: WALLET_READY }, ['addr(a)', 'addr(b)'])).toEqual({ type: WALLET_ACCOUNTS, accounts: ['addr(a)', 'addr(b)'] });
});

test('wallet_opener__wallet_answer__other_type__null', () => {
  expect(walletAnswer({ type: WALLET_ACCOUNTS }, ['addr(a)'])).toBeNull();
});

test('wallet_opener__wallet_answer__not_object__null', () => {
  expect(walletAnswer(WALLET_READY, ['addr(a)'])).toBeNull();
});
