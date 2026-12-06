import { expect, test } from 'vitest';
import { bandTiles, blockOf, lineWindow, paintOrder, projectBlocks, runEnds } from '@/lib/utils/block-line';

const tx = (virtual: number, fee: number) => ({ virtual, fee, cluster: 0 });

test('block_line__block_of__coinbase__counted_not_sized', () => {
  const block = blockOf([tx(200, 0), tx(100, 1_000), tx(100, 200)]);
  expect(block.count).toBe(3);
  expect(block.size).toBe(200);
  expect(block.fee).toBe(1_200);
});

test('block_line__block_of__same_band__one_band_of_summed_rate', () => {
  const block = blockOf([tx(200, 0), tx(100, 1_000), tx(300, 3_300)]);
  expect(block.bands).toEqual([{ rate: 10.75, size: 400, fee: 4_300 }]);
});

test('block_line__block_of__distinct_bands__descending_rate', () => {
  const block = blockOf([tx(200, 0), tx(100, 100), tx(100, 5_000), tx(100, 300)]);
  expect(block.bands.map((band) => band.rate)).toEqual([50, 3, 1]);
});

test('block_line__block_of__rates__ends_and_middle_byte', () => {
  const block = blockOf([tx(200, 0), tx(100, 100), tx(300, 15_000), tx(100, 300)]);
  expect(block.maximum).toBe(50);
  expect(block.median).toBe(50);
  expect(block.minimum).toBe(1);
});

test('block_line__block_of__coinbase_only__empty', () => {
  const block = blockOf([tx(200, 0)]);
  expect(block.bands).toEqual([]);
  expect(block.median).toBe(0);
});

test('block_line__project_blocks__skip__template_left_out', () => {
  const blocks = projectBlocks([[10, 60], [5, 60]], 50, 3, 100);
  expect(blocks.length).toBe(1);
  expect(blocks[0].size).toBe(70);
  expect(blocks[0].fee).toBe(400);
});

test('block_line__project_blocks__entry_over_capacity__spans_blocks', () => {
  const blocks = projectBlocks([[4, 250]], 0, 3, 100);
  expect(blocks.map((block) => block.size)).toEqual([100, 100, 50]);
  expect(blocks.map((block) => block.median)).toEqual([4, 4, 4]);
});

test('block_line__project_blocks__count__limited', () => {
  const blocks = projectBlocks([[4, 1_000]], 0, 2, 100);
  expect(blocks.length).toBe(2);
});

test('block_line__band_tiles__full_block__covers_face', () => {
  const block = blockOf([tx(200, 0), tx(60, 600), tx(40, 40)]);
  const tiles = bandTiles(block, 10, 10, 100);
  const area = tiles.reduce((sum, tile) => sum + tile.rect.width * tile.rect.height, 0);
  expect(area).toBeCloseTo(100, 9);
});

test('block_line__band_tiles__half_block__half_face', () => {
  const block = blockOf([tx(200, 0), tx(50, 500)]);
  const tiles = bandTiles(block, 10, 10, 100);
  expect(tiles[0].rect.width * tiles[0].rect.height).toBeCloseTo(50, 9);
});

test('block_line__band_tiles__rectangle__within_face', () => {
  const block = blockOf([tx(200, 0), tx(60, 600), tx(40, 40)]);
  const tiles = bandTiles(block, 1, 0.625, 100);
  const area = tiles.reduce((sum, tile) => sum + tile.rect.width * tile.rect.height, 0);
  expect(area).toBeCloseTo(0.625, 9);
  expect(Math.max(...tiles.map((tile) => tile.rect.y + tile.rect.height))).toBeLessThanOrEqual(0.625 + 1e-9);
});

test('block_line__paint_order__row__right_first', () => {
  const rects = [
    { x: 0, y: 0, width: 1, height: 1 },
    { x: 1, y: 0, width: 1, height: 1 },
  ];
  expect(paintOrder(rects)).toEqual([1, 0]);
});

test('block_line__paint_order__column__top_first', () => {
  const rects = [
    { x: 0, y: 1, width: 1, height: 1 },
    { x: 0, y: 0, width: 1, height: 1 },
  ];
  expect(paintOrder(rects)).toEqual([1, 0]);
});

test('block_line__paint_order__treemap__each_after_those_behind', () => {
  const rects = [
    { x: 0, y: 0, width: 1, height: 2 },
    { x: 1, y: 0, width: 1, height: 1 },
    { x: 1, y: 1, width: 1, height: 1 },
  ];
  expect(paintOrder(rects)).toEqual([1, 2, 0]);
});

test('block_line__line_window__start__first_slots', () => {
  expect(lineWindow(100, 0, 300, 100, 30)).toEqual({ highest: 100, lowest: 97 });
});

test('block_line__line_window__scrolled__slots_in_view', () => {
  expect(lineWindow(100, 1_050, 300, 100, 30)).toEqual({ highest: 90, lowest: 86 });
});

test('block_line__line_window__past_genesis__lowest_zero', () => {
  expect(lineWindow(5, 400, 1_000, 100, 30)).toEqual({ highest: 2, lowest: 0 });
});

test('block_line__run_ends__within_run__one_end', () => {
  expect(runEnds(13, 20, 12)).toEqual([23]);
});

test('block_line__run_ends__across_runs__each_end', () => {
  expect(runEnds(0, 24, 12)).toEqual([11, 23, 35]);
});

test('block_line__run_ends__none__empty', () => {
  expect(runEnds(30, 20, 12)).toEqual([]);
});
