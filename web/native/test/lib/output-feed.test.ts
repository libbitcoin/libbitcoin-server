import { expect, test } from 'vitest';
import { outputNotice, outputStopTarget, outputTarget, parseOutputFrame, type OutputState } from '@/lib/output-feed';

const tx = 'aa'.repeat(32);
const spender = 'bb'.repeat(32);
const rival = 'cc'.repeat(32);

function output(height: number | null, spenders: OutputState['spenders'] = []): OutputState {
  return { hash: tx, index: 1, height, spenders };
}

test('output_feed__targets__subscribe_and_stop', () => {
  expect([outputTarget(tx, 1), outputStopTarget(tx, 1)]).toEqual([`/v1/output/${tx}/1/subscribe?format=json`, `/v1/output/${tx}/1/subscribe?stop=true`]);
});

test('output_feed__parse__response__output', () => {
  expect(parseOutputFrame(JSON.stringify(output(5)), tx, 1)).toEqual({ kind: 'output', output: output(5) });
});

test('output_feed__parse__notification__output', () => {
  expect(parseOutputFrame(JSON.stringify({ notify: 'output', data: output(null) }), tx, 1)).toEqual({ kind: 'output', output: output(null) });
});

test('output_feed__parse__removal__removed', () => {
  expect(parseOutputFrame(JSON.stringify({ notify: 'output', data: { hash: tx, index: 1, removed: 'unknown' } }), tx, 1)).toEqual({ kind: 'removed', reason: 'unknown' });
});

test('output_feed__parse__other_output__none', () => {
  expect(parseOutputFrame(JSON.stringify(output(5)), tx, 2)).toEqual({ kind: 'none' });
});

test('output_feed__parse__other_notification__none', () => {
  expect(parseOutputFrame(JSON.stringify({ notify: 'account', data: output(5) }), tx, 1)).toEqual({ kind: 'none' });
});

test('output_feed__parse__text__none', () => {
  expect([parseOutputFrame('', tx, 1), parseOutputFrame('Bad Request', tx, 1)]).toEqual([{ kind: 'none' }, { kind: 'none' }]);
});

test('output_feed__notice__first__none', () => {
  expect(outputNotice(undefined, output(5))).toBeUndefined();
});

test('output_feed__notice__unchanged__none', () => {
  expect(outputNotice(output(5), output(5))).toBeUndefined();
});

test('output_feed__notice__tx_confirmed__confirmed', () => {
  expect(outputNotice(output(null), output(7))?.title).toBe('Transaction confirmed');
});

test('output_feed__notice__tx_reorganized__unconfirmed', () => {
  expect(outputNotice(output(7), output(null))?.title).toBe('Transaction unconfirmed');
});

test('output_feed__notice__removed__dropped', () => {
  expect(outputNotice(output(null), undefined, 'unconfirmable')).toEqual({ title: 'Transaction dropped', body: 'aaaaaaaa…aaaaaaaa is unconfirmable.' });
});

test('output_feed__notice__spend_confirmed__spent', () => {
  expect(outputNotice(output(5, [{ hash: spender, index: 0, height: null }]), output(5, [{ hash: spender, index: 0, height: 6 }]))?.title).toBe('Output spent');
});

test('output_feed__notice__spend_reorganized__unspent', () => {
  expect(outputNotice(output(5, [{ hash: spender, index: 0, height: 6 }]), output(5, [{ hash: spender, index: 0, height: null }]))?.title).toBe('Output unspent');
});

test('output_feed__notice__pending_spend__spending', () => {
  expect(outputNotice(output(5), output(5, [{ hash: spender, index: 0, height: null }]))?.title).toBe('Output spending');
});

test('output_feed__notice__pending_rival__conflict', () => {
  expect(outputNotice(output(5, [{ hash: spender, index: 0, height: null }]), output(5, [{ hash: spender, index: 0, height: null }, { hash: rival, index: 2, height: null }]))?.title).toBe('Output conflict');
});

test('output_feed__notice__pending_spend_left__unspent', () => {
  expect(outputNotice(output(5, [{ hash: spender, index: 0, height: null }]), output(5))?.title).toBe('Output unspent');
});
