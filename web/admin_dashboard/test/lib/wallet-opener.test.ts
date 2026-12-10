import { expect, test } from 'vitest';
import { WALLET_ACCOUNTS, WALLET_READY, walletAccounts, walletAnswer } from '@/lib/wallet-opener';

test('wallet_opener__wallet_answer__ready__accounts', () => {
  expect(walletAnswer({ type: WALLET_READY }, ['addr(a)', 'addr(b)'])).toEqual({ type: WALLET_ACCOUNTS, accounts: ['addr(a)', 'addr(b)'] });
});

test('wallet_opener__wallet_answer__other_type__null', () => {
  expect(walletAnswer({ type: WALLET_ACCOUNTS }, ['addr(a)'])).toBeNull();
});

test('wallet_opener__wallet_answer__not_object__null', () => {
  expect(walletAnswer(WALLET_READY, ['addr(a)'])).toBeNull();
});

test('wallet_opener__wallet_accounts__named__ordered_unique', () => {
  expect(walletAccounts({ donate: 'addr(d)', stratum_v1: 'addr(a)', stratum_sl: 'addr(a)', account1: 'wpkh(x)' })).toEqual(['addr(d)', 'addr(a)', 'wpkh(x)']);
});
