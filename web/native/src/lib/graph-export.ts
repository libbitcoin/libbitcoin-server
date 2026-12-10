import type { GraphTransaction } from './api/transaction-graph';
import type { GraphWorkspace } from './graph-workspace';

export function downloadGraph(content: string, type: string, filename: string) {
  const url = URL.createObjectURL(new Blob([content], { type }));
  const link = document.createElement('a');
  link.href = url;
  link.download = filename;
  document.body.append(link);
  link.click();
  link.remove();
  setTimeout(() => {
    URL.revokeObjectURL(url);
  }, 1000);
}

export function graphSnapshot(
  root: string,
  workspace: GraphWorkspace,
  transactions: GraphTransaction[],
  discovery: { checked: number; total: number; failed: number },
  staleTransactions: string[] = []
) {
  return JSON.stringify(
    {
      version: 1,
      kind: 'libbitcoin-transaction-graph-snapshot',
      capturedAt: new Date().toISOString(),
      root,
      interpretation:
        'Connections identify spent outputs. They do not establish ownership or trace particular input funds to destination outputs. This snapshot includes only data loaded in this workspace.',
      workspace,
      staleTransactions,
      discovery,
      transactions,
    },
    null,
    2
  );
}

/** Standalone SVG of the current visible view, with resolved theme colors. */
export function exportGraphSvg(source: SVGSVGElement): string {
  const clone = source.cloneNode(true) as SVGSVGElement;
  const originals = [source, ...source.querySelectorAll('*')];
  const copies = [clone, ...clone.querySelectorAll('*')];
  const properties = [
    'fill',
    'stroke',
    'stroke-width',
    'stroke-opacity',
    'stroke-dasharray',
    'opacity',
    'font-size',
    'font-family',
    'font-weight',
    'text-anchor',
  ];
  for (const [index, element] of originals.entries()) {
    const style = getComputedStyle(element);
    copies[index].setAttribute(
      'style',
      properties.map((property) => `${property}:${style.getPropertyValue(property)}`).join(';')
    );
    copies[index].removeAttribute('tabindex');
    copies[index].removeAttribute('class');
  }
  clone.setAttribute('xmlns', 'http://www.w3.org/2000/svg');
  clone.setAttribute('width', String(source.clientWidth));
  clone.setAttribute('height', String(source.clientHeight));
  const background = document.createElementNS('http://www.w3.org/2000/svg', 'rect');
  background.setAttribute('width', '100%');
  background.setAttribute('height', '100%');
  background.setAttribute(
    'fill',
    getComputedStyle(source).getPropertyValue('--theme-background').trim() || '#0b1220'
  );
  clone.insertBefore(background, clone.firstChild);
  const title = document.createElementNS('http://www.w3.org/2000/svg', 'title');
  title.textContent = `Transaction connections · visible view · ${new Date().toISOString()}`;
  clone.insertBefore(title, clone.firstChild);
  return new XMLSerializer().serializeToString(clone);
}
