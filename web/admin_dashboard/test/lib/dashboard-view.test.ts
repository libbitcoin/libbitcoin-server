import { expect, test } from 'vitest';
import { searchOf, viewOf } from '@/lib/dashboard-view';

test('dashboard_view__view_of__named__view', () => {
  expect(viewOf('?view=mining')).toBe('mining');
});

test('dashboard_view__view_of__other_parameters__view', () => {
  expect(viewOf('?a=1&view=logs')).toBe('logs');
});

test('dashboard_view__view_of__unknown__overview', () => {
  expect(viewOf('?view=other')).toBe('overview');
});

test('dashboard_view__view_of__empty__overview', () => {
  expect(viewOf('')).toBe('overview');
});

test('dashboard_view__search_of__view__parameter', () => {
  expect(searchOf('events')).toBe('?view=events');
});

test('dashboard_view__search_of__overview__empty', () => {
  expect(searchOf('overview')).toBe('');
});
