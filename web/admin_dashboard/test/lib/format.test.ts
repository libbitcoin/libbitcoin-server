import { expect, test } from 'vitest';
import { formatCapacity, formatElapsed, formatIsoTimestamp } from '@/lib/format';

test('format__format_elapsed__negative__zero_seconds', () => {
  expect(formatElapsed(-5_000)).toBe('0s');
});

test('format__format_elapsed__seconds__seconds', () => {
  expect(formatElapsed(59_999)).toBe('59s');
});

test('format__format_elapsed__minutes__minutes_seconds', () => {
  expect(formatElapsed(61_000)).toBe('1m 1s');
});

test('format__format_elapsed__hours__hours_minutes', () => {
  expect(formatElapsed(3_660_000)).toBe('1h 1m');
});

test('format__format_elapsed__days__days_hours', () => {
  expect(formatElapsed(90_000_000)).toBe('1d 1h');
});

test('format__format_iso_timestamp__epoch__iso', () => {
  expect(formatIsoTimestamp(0)).toBe('1970-01-01T00:00:00.000Z');
});

test('format__format_iso_timestamp__not_finite__undefined', () => {
  expect(formatIsoTimestamp(Number.NaN)).toBeUndefined();
});

test('format__format_capacity__binary_memory__whole_gigabytes', () => {
  expect(formatCapacity(34_359_738_368, true)).toBe('32 GB');
});

test('format__format_capacity__drive_within_percent__nominal_terabyte', () => {
  expect(formatCapacity(998_873_493_504, false)).toBe('1 TB');
});

test('format__format_capacity__drive_below_percent__gigabytes', () => {
  expect(formatCapacity(960_197_124_096, false)).toBe('960 GB');
});

test('format__format_capacity__drive_over_unit__terabytes', () => {
  expect(formatCapacity(2_000_398_934_016, false)).toBe('2 TB');
});
