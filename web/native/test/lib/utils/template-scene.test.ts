import { expect, test } from 'vitest';
import { squarify, type Rect } from '@/lib/utils/pool-template';
import { feePosition, mixColor, parseHexColor, stripOrder, tileStrips } from '@/lib/utils/template-scene';
import {
  loadHeightMode,
  loadSectionExpanded,
  loadTemplateDisplay,
  saveHeightMode,
  saveSectionExpanded,
  saveTemplateDisplay,
} from '@/lib/utils/template-settings';

test('template_scene__parse_hex_color__long__rgb', () => {
  expect(parseHexColor('#ffa022', [0, 0, 0])).toEqual([255, 160, 34]);
});

test('template_scene__parse_hex_color__short__rgb', () => {
  expect(parseHexColor(' #fa2 ', [0, 0, 0])).toEqual([255, 170, 34]);
});

test('template_scene__parse_hex_color__invalid__fallback', () => {
  expect(parseHexColor('rgb(1, 2, 3)', [7, 8, 9])).toEqual([7, 8, 9]);
});

test('template_scene__mix_color__share__weighted', () => {
  expect(mixColor([200, 100, 0], [0, 0, 100], 50)).toBe('rgb(100,50,50)');
});

test('template_scene__mix_color__shade__darkened', () => {
  expect(mixColor([200, 100, 0], [0, 0, 0], 100, 0.5)).toBe('rgb(100,50,0)');
});

test('template_scene__fee_position__largest_below_floor__zero', () => {
  expect(feePosition(13, 14)).toBe(0);
});

test('template_scene__fee_position__largest_at_floor__zero', () => {
  expect(feePosition(100, 100)).toBe(0);
});

test('template_scene__fee_position__largest_below_decade__decade_scale', () => {
  expect(feePosition(316, 500)).toBeCloseTo(0.5, 2);
});

test('template_scene__fee_position__largest__one', () => {
  expect(feePosition(5000, 5000)).toBe(1);
});

test('template_scene__fee_position__below_floor__zero', () => {
  expect(feePosition(13, 5000)).toBe(0);
});

test('template_scene__fee_position__empty_view__zero', () => {
  expect(feePosition(0, -Infinity)).toBe(0);
});

function memoryStorage(): Storage {
  const entries = new Map<string, string>();
  return {
    get length() {
      return entries.size;
    },
    clear: () => {
      entries.clear();
    },
    getItem: (key) => entries.get(key) ?? null,
    key: (index) => [...entries.keys()][index] ?? null,
    removeItem: (key) => {
      entries.delete(key);
    },
    setItem: (key, value) => {
      entries.set(key, value);
    },
  };
}

test('template_settings__load_template_display__unset__2d', () => {
  expect(loadTemplateDisplay(memoryStorage())).toBe('2d');
});

test('template_settings__save_template_display__3d__loads_3d', () => {
  const storage = memoryStorage();
  saveTemplateDisplay('3d', storage);
  expect(loadTemplateDisplay(storage)).toBe('3d');
});

test('template_settings__save_template_display__4d__loads_4d', () => {
  const storage = memoryStorage();
  saveTemplateDisplay('4d', storage);
  expect(loadTemplateDisplay(storage)).toBe('4d');
});

test('template_settings__load_template_display__no_storage__2d', () => {
  expect(loadTemplateDisplay(null)).toBe('2d');
});

test('template_settings__load_section_expanded__unset__expanded', () => {
  expect(loadSectionExpanded('details', memoryStorage())).toBe(true);
});

test('template_settings__save_section_expanded__collapsed__loads_collapsed', () => {
  const storage = memoryStorage();
  saveSectionExpanded('size', false, storage);
  expect(loadSectionExpanded('size', storage)).toBe(false);
  expect(loadSectionExpanded('details', storage)).toBe(true);
});

test('template_settings__load_section_expanded__no_storage__expanded', () => {
  expect(loadSectionExpanded('details', null)).toBe(true);
});

test('template_settings__load_height_mode__unset__chunk', () => {
  expect(loadHeightMode(memoryStorage())).toBe('chunk');
});

test('template_settings__save_height_mode__fee__loads_fee', () => {
  const storage = memoryStorage();
  saveHeightMode('fee', storage);
  expect(loadHeightMode(storage)).toBe('fee');
});

const areas = (count: number, seed: number) =>
  Array.from({ length: count }, (_, index) => 1 + ((index * 7919 + seed * 104_729) % 97) ** 2 / 40);

// Whether the segment from the eye to a point crosses the inside of a rect.
function crosses(eye: [number, number], point: [number, number], rect: Rect): boolean {
  let enter = 0;
  let leave = 1;
  const clip = (from: number, to: number, low: number, high: number) => {
    const span = to - from;
    if (Math.abs(span) < 1e-12) return from > low && from < high;
    const first = (low - from) / span;
    const second = (high - from) / span;
    enter = Math.max(enter, Math.min(first, second));
    leave = Math.min(leave, Math.max(first, second));
    return true;
  };
  const within =
    clip(eye[0], point[0], rect.x, rect.x + rect.width) &&
    clip(eye[1], point[1], rect.y, rect.y + rect.height);
  return within && leave - enter > 1e-6;
}

// The pairs of tiles drawn in the wrong order: one drawn before another
// that it hides part of, seen from the eye.
function misdrawn(count: number, seed: number, eye: [number, number]): number {
  const total = areas(count, seed).reduce((sum, area) => sum + area, 0);
  const rects = squarify(
    areas(count, seed).map((area) => (area * 160) / total),
    16,
    10
  );
  const order = new Uint32Array(count);
  stripOrder(rects, tileStrips(rects), eye[0], eye[1], order);
  let wrong = 0;
  order.forEach((front, drawn) => {
    order.subarray(drawn + 1).forEach((back) => {
      const rect = rects[back];
      const center: [number, number] = [rect.x + rect.width / 2, rect.y + rect.height / 2];
      if (crosses(eye, center, rects[front])) wrong += 1;
    });
  });
  return wrong;
}

test('template_scene__tile_strips__column_then_band__split_at_their_ends', () => {
  const rects = [
    { x: 0, y: 0, width: 2, height: 3 },
    { x: 0, y: 3, width: 2, height: 1 },
    { x: 2, y: 0, width: 1, height: 4 },
  ];
  expect(tileStrips(rects)).toEqual([
    { start: 0, end: 2, column: true, split: 2 },
    { start: 2, end: 3, column: true, split: 3 },
  ]);
});

test('template_scene__tile_strips__single_tile_above_the_rest__band', () => {
  const rects = [
    { x: 0, y: 0, width: 4, height: 1 },
    { x: 0, y: 1, width: 2, height: 3 },
    { x: 2, y: 1, width: 2, height: 3 },
  ];
  expect(tileStrips(rects)).toEqual([
    { start: 0, end: 1, column: false, split: 1 },
    { start: 1, end: 3, column: false, split: 4 },
  ]);
});

test('template_scene__strip_order__eye_beyond_column__column_first', () => {
  const rects = [
    { x: 0, y: 0, width: 1, height: 1 },
    { x: 0, y: 1, width: 1, height: 1 },
    { x: 1, y: 0, width: 1, height: 2 },
  ];
  const order = new Uint32Array(3);
  stripOrder(rects, tileStrips(rects), 5, 5, order);
  expect([...order]).toEqual([0, 1, 2]);
});

test('template_scene__strip_order__eye_before_column__column_last', () => {
  const rects = [
    { x: 0, y: 0, width: 1, height: 1 },
    { x: 0, y: 1, width: 1, height: 1 },
    { x: 1, y: 0, width: 1, height: 2 },
  ];
  const order = new Uint32Array(3);
  stripOrder(rects, tileStrips(rects), -5, -5, order);
  expect([...order]).toEqual([2, 1, 0]);
});

test('template_scene__strip_order__offset_and_base__applied', () => {
  const rects = [{ x: 0, y: 0, width: 1, height: 1 }];
  const order = new Uint32Array(3);
  expect(stripOrder(rects, tileStrips(rects), 0, 0, order, 2, 7)).toBe(3);
  expect([...order]).toEqual([0, 0, 7]);
});

test('template_scene__strip_order__eye_at_corners__no_tile_drawn_before_one_it_hides', () => {
  expect(misdrawn(300, 1, [-9, -7])).toBe(0);
  expect(misdrawn(300, 2, [25, -7])).toBe(0);
  expect(misdrawn(300, 3, [25, 17])).toBe(0);
  expect(misdrawn(300, 4, [-9, 17])).toBe(0);
});

test('template_scene__strip_order__eye_over_tiles__no_tile_drawn_before_one_it_hides', () => {
  expect(misdrawn(300, 5, [8, 5])).toBe(0);
  expect(misdrawn(300, 6, [3.3, 8.1])).toBe(0);
  expect(misdrawn(300, 7, [12.7, 1.9])).toBe(0);
});

test('template_scene__strip_order__eye_beside_tiles__no_tile_drawn_before_one_it_hides', () => {
  expect(misdrawn(300, 8, [8, -6])).toBe(0);
  expect(misdrawn(300, 9, [-6, 5])).toBe(0);
  expect(misdrawn(300, 10, [30, 4])).toBe(0);
});
