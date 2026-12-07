import { expect, test } from 'vitest';
import { pathOf, viewOf } from '@/lib/dashboard-view';

test('dashboard_view__view_of__named__view', () => {
  expect(viewOf('/v1/mining')).toBe('mining');
});

test('dashboard_view__view_of__wallet__view', () => {
  expect(viewOf('/v1/wallet')).toBe('wallet');
});

test('dashboard_view__view_of__metrics__view', () => {
  expect(viewOf('/v1/metrics')).toBe('metrics');
});

test('dashboard_view__view_of__trailing_slash__view', () => {
  expect(viewOf('/v1/logs/')).toBe('logs');
});

test('dashboard_view__view_of__unknown__overview', () => {
  expect(viewOf('/v1/other')).toBe('overview');
});

test('dashboard_view__view_of__unversioned__overview', () => {
  expect(viewOf('/events')).toBe('overview');
});

test('dashboard_view__view_of__overview_name__overview', () => {
  expect(viewOf('/v1/overview')).toBe('overview');
});

test('dashboard_view__view_of__root__overview', () => {
  expect(viewOf('/')).toBe('overview');
});

test('dashboard_view__path_of__view__versioned_path', () => {
  expect(pathOf('events')).toBe('/v1/events');
});

test('dashboard_view__path_of__overview__root', () => {
  expect(pathOf('overview')).toBe('/');
});
