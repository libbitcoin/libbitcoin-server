import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { useLocation, useNavigate } from 'react-router-dom';
import { classifySearchQuery } from '@/lib/utils/search';
import { copyTextToClipboard } from '@/lib/utils/clipboard';
import { formatHash } from '@/lib/utils/format';
import { scriptHashFromAddress } from '@/lib/api/providers/libbitcoin-mapper';
import { useNetwork, useServerConfiguration } from '@/lib/hooks/useBlockchainData';
import { useServerInfo, useTurbo } from '@/lib/api/client';
import {
  addressPath,
  blockByHeightPath,
  blocksPath,
  dashboardPath,
  investigationsPath,
  searchPath,
  topPath,
  transactionOutputPath,
} from '@/lib/utils/routes';
import { rememberLibbitcoinAddressAlias } from '@/lib/utils/libbitcoin-address-alias';

type PaletteInputMode = 'default' | 'command' | 'recents';

type RecentKind = 'block' | 'tx' | 'address';

interface RecentItem {
  kind: RecentKind;
  id: string;
  path: string;
  seenAtMs: number;
}

interface PaletteItem {
  id: string;
  section: string;
  label: string;
  detail?: string;
  keywords?: string[];
  onSelect: () => void | Promise<void>;
}

const RECENTS_STORAGE_KEY = 'recentlyViewed';
const MAX_RECENTS = 50;

function getLocalStorage() {
  const window_ = (globalThis as unknown as { window?: Window }).window;
  if (!window_) return null;
  try {
    return window_.localStorage;
  } catch {
    return null;
  }
}

function parseRecents(raw: string | null): RecentItem[] {
  if (!raw) return [];
  try {
    const data: unknown = JSON.parse(raw);
    if (!Array.isArray(data)) return [];
    const parsed: RecentItem[] = [];
    for (const entry of data) {
      if (!entry || typeof entry !== 'object') continue;
      const record = entry as Partial<RecentItem> & { providerId?: unknown };
      if (record.kind !== 'block' && record.kind !== 'tx' && record.kind !== 'address') continue;
      if (typeof record.id !== 'string' || !record.id.trim()) continue;
      if (typeof record.path !== 'string' || !record.path.trim()) continue;
      if (typeof record.seenAtMs !== 'number' || !Number.isFinite(record.seenAtMs)) continue;
      if (record.providerId !== 'libbitcoin') continue;
      parsed.push({
        kind: record.kind,
        id: record.id,
        path: record.path,
        seenAtMs: record.seenAtMs,
      });
    }
    parsed.sort((a, b) => b.seenAtMs - a.seenAtMs);
    return parsed.slice(0, MAX_RECENTS);
  } catch {
    return [];
  }
}

function saveRecents(storage: Storage, items: RecentItem[]) {
  try {
    // Preserve the stored source marker so older history can still be filtered safely.
    storage.setItem(
      RECENTS_STORAGE_KEY,
      JSON.stringify(
        items.slice(0, MAX_RECENTS).map((item) => ({ ...item, providerId: 'libbitcoin' }))
      )
    );
  } catch {
    // ignore storage failures
  }
}

function upsertRecent(items: RecentItem[], next: RecentItem) {
  const filtered = items.filter((item) => item.path !== next.path);
  const merged = [next, ...filtered];
  return merged.slice(0, MAX_RECENTS);
}

function deriveRecentFromPath(pathname: string): { kind: RecentKind; id: string } | null {
  const parts = pathname.split('/').filter(Boolean);
  if (parts.length < 2) return null;
  if (parts[0] !== 'v1') return null;

  if (parts[1] === 'tx' && parts.length === 3) {
    const id = decodeURIComponent(parts[2]).trim();
    return id ? { kind: 'tx', id } : null;
  }

  if (parts[1] === 'address' && parts.length === 3) {
    const id = decodeURIComponent(parts[2]).trim();
    return id ? { kind: 'address', id } : null;
  }

  if (parts[1] === 'block' && parts.length === 4) {
    const mode = parts[2];
    if (mode !== 'hash' && mode !== 'height') return null;
    const id = decodeURIComponent(parts[3]).trim();
    return id ? { kind: 'block', id } : null;
  }

  return null;
}

function labelForRecent(item: RecentItem) {
  const prefix = item.kind === 'tx' ? 'Transaction' : item.kind === 'block' ? 'Block' : 'Address';
  if (item.kind === 'address') return `${prefix} ${item.id}`;
  if (item.kind === 'block' && /^\d+$/u.test(item.id)) return `${prefix} ${item.id}`;
  return `${prefix} ${formatHash(item.id, 12)}`;
}

function matching(items: PaletteItem[], query: string) {
  const text = query.trim().toLowerCase();
  if (!text) return items;
  const includes = (value: string) => value.toLowerCase().includes(text);
  return items.filter(({ label, detail, keywords }) =>
    includes(label) || (detail && includes(detail)) || keywords?.some((word) => includes(word))
  );
}

function getCurrentIdentifier(pathname: string) {
  const recent = deriveRecentFromPath(pathname);
  if (!recent) return null;
  const label = recent.kind === 'tx' ? 'TxID' : recent.kind === 'block' ? 'Block' : 'Address';
  return { kind: recent.kind, id: recent.id, label };
}

function getInputMode(query: string): PaletteInputMode {
  const trimmedStart = query.trimStart();
  if (trimmedStart.startsWith('>')) return 'command';
  if (trimmedStart.startsWith('#')) return 'recents';
  return 'default';
}

function tokenize(input: string) {
  return input
    .trim()
    .split(/\s+/u)
    .map((token) => token.trim())
    .filter(Boolean);
}

function normalizeRecentKind(token: string): RecentKind | null {
  const normalized = token.trim().toLowerCase();
  if (normalized === 'tx' || normalized === 'transaction' || normalized === 'transactions')
    return 'tx';
  if (normalized === 'block' || normalized === 'blocks') return 'block';
  if (normalized === 'address' || normalized === 'addr' || normalized === 'addresses')
    return 'address';
  return null;
}

export function CommandPalette() {
  const navigate = useNavigate();
  const location = useLocation();
  const serverInfo = useServerInfo();
  const { network, params: networkParams } = useNetwork();
  const { data: configuration } = useServerConfiguration();
  const { turbo, setTurbo } = useTurbo();

  const storage = useMemo(() => getLocalStorage(), []);
  const [recents, setRecents] = useState<RecentItem[]>(() =>
    storage ? parseRecents(storage.getItem(RECENTS_STORAGE_KEY)) : []
  );

  const [isOpen, setIsOpen] = useState(false);
  const [query, setQuery] = useState('');
  const [activeIndex, setActiveIndex] = useState(0);
  const [statusMessage, setStatusMessage] = useState<string | null>(null);
  const restoreFocusRef = useRef<HTMLElement | null>(null);

  const showStatus = useCallback((message: string) => {
    setStatusMessage(message);
  }, []);

  const openPalette = useCallback(() => {
    const document_ = (globalThis as unknown as { document?: Document }).document;
    restoreFocusRef.current = (document_?.activeElement as HTMLElement | null) ?? null;
    setIsOpen(true);
    setQuery('');
    setActiveIndex(0);
    setStatusMessage(null);
  }, []);

  const closePalette = useCallback(() => {
    setIsOpen(false);
    const target = restoreFocusRef.current;
    restoreFocusRef.current = null;
    if (!target) return;
    globalThis.setTimeout(() => {
      target.focus();
    }, 0);
  }, []);

  const dismissPalette = useCallback(() => {
    setIsOpen(false);
  }, []);

  const inputRef = useCallback((node: HTMLInputElement | null) => {
    if (!node) return;
    node.focus();
    node.select();
  }, []);

  useEffect(() => {
    if (!statusMessage) return;
    const timeout = setTimeout(() => {
      setStatusMessage(null);
    }, 1500);
    return () => {
      clearTimeout(timeout);
    };
  }, [statusMessage]);

  const currentIdentifier = useMemo(
    () => getCurrentIdentifier(location.pathname),
    [location.pathname]
  );

  useEffect(() => {
    if (!storage) return;
    const derived = deriveRecentFromPath(location.pathname);
    if (!derived) return;
    const next: RecentItem = {
      kind: derived.kind,
      id: derived.id,
      path: location.pathname,
      seenAtMs: Date.now(),
    };
    setRecents((prev) => {
      const merged = upsertRecent(prev, next);
      saveRecents(storage, merged);
      return merged;
    });
  }, [location.pathname, storage]);

  useEffect(() => {
    const window_ = (globalThis as unknown as { window?: Window }).window;
    if (!window_) return;

    const onKeyDown = (event: KeyboardEvent) => {
      if (!event.key) return;
      const key = event.key.toLowerCase();
      const isCommandK = (event.metaKey || event.ctrlKey) && key === 'k';
      if (!isCommandK) return;

      event.preventDefault();
      if (isOpen) {
        closePalette();
      } else {
        openPalette();
      }
    };

    window_.addEventListener('keydown', onKeyDown);
    return () => {
      window_.removeEventListener('keydown', onKeyDown);
    };
  }, [closePalette, isOpen, openPalette]);

  if (!isOpen) return null;

  const inputMode = getInputMode(query);
  const command = inputMode === 'command';
  const prefix = command ? 'cmd.' : '';

  const go = (path: () => string) => () => {
    dismissPalette();
    void navigate(path());
  };

  const recentAction = (item: RecentItem): PaletteItem => ({
    id: `recent.${item.kind}.${item.path}`,
    section: 'Recently Viewed',
    label: labelForRecent(item),
    keywords: [item.kind, item.id],
    onSelect: go(() => item.path),
  });

  const clearRecentsAction: PaletteItem = {
    id: 'recent.clear',
    section: 'History',
    label: 'Clear recently viewed',
    keywords: ['recent', 'history', 'clear'],
    onSelect: () => {
      setRecents([]);
      try {
        storage?.removeItem(RECENTS_STORAGE_KEY);
      } catch {
        // Storage may be unavailable.
      }
    },
  };

  function navigationActions(): PaletteItem[] {
    return [
      {
        id: `${prefix}nav.investigations`,
        section: 'Navigation',
        label: 'Open saved investigations',
        keywords: ['investigations', 'saved', 'bookmarks', 'notes'],
        onSelect: go(investigationsPath),
      },
      {
        id: `${prefix}nav.dashboard`,
        section: 'Navigation',
        label: 'Go to Dashboard',
        keywords: ['dashboard', 'home'],
        onSelect: go(dashboardPath),
      },
      {
        id: `${prefix}nav.blocks`,
        section: 'Navigation',
        label: 'Go to Blocks',
        keywords: ['blocks', 'block list'],
        onSelect: go(blocksPath),
      },
      {
        id: `${prefix}nav.latestBlock`,
        section: 'Navigation',
        label: 'Go to Latest Block',
        keywords: ['latest', 'top'],
        onSelect: go(topPath),
      },
    ];
  }

  function clipboardActions(): PaletteItem[] {
    const actions: PaletteItem[] = [
      {
        id: `${prefix}copy.url`,
        section: 'Clipboard',
        label: 'Copy current URL',
        keywords: command ? ['copy', 'url', 'link'] : ['copy', 'url', 'link', 'share'],
        onSelect: async () => {
          const url = (globalThis as { window?: Window }).window?.location.href;
          if (!url) return;
          const ok = await copyTextToClipboard(url);
          showStatus(ok ? 'Copied URL to clipboard' : 'Failed to copy URL');
        },
      },
    ];
    if (currentIdentifier?.id) {
      const { id, label, kind } = currentIdentifier;
      actions.push({
        id: `${prefix}copy.identifier`,
        section: 'Clipboard',
        label: `Copy ${label}`,
        detail: id,
        keywords: ['copy', kind, label.toLowerCase()],
        onSelect: async () => {
          const ok = await copyTextToClipboard(id);
          showStatus(ok ? `Copied ${label}` : `Failed to copy ${label}`);
        },
      });
    } else if (command) {
      actions.push({
        id: 'cmd.copy.identifier.unavailable',
        section: 'Clipboard',
        label: 'Copy identifier (unavailable on this page)',
        keywords: ['copy', 'id', 'identifier'],
        onSelect: () => {
          showStatus('No identifier on this page');
        },
      });
    }
    const { endpoint } = serverInfo;
    if (endpoint) {
      actions.push({
        id: `${prefix}copy.endpoint`,
        section: 'Clipboard',
        label: 'Copy server endpoint',
        detail: endpoint,
        keywords: command ? ['copy', 'endpoint', 'api'] : ['copy', 'endpoint', 'api', 'server', 'url'],
        onSelect: async () => {
          const ok = await copyTextToClipboard(endpoint);
          showStatus(ok ? 'Copied endpoint' : 'Failed to copy endpoint');
        },
      });
    }
    return actions;
  }

  const items: PaletteItem[] = (() => {
    const trimmedStart = query.trimStart();

    if (command) {
      const raw = trimmedStart.slice(1);
      const tokens = tokenize(raw);
      const commandToken = (tokens[0] ?? '').toLowerCase();
      const args = tokens.slice(1);
      const argsText = args.join(' ').trim();

      const commandSuggestions: PaletteItem[] = [
        {
          id: 'cmd.turbo',
          section: 'Commands',
          label: 'turbo — set turbo on/off',
          keywords: ['turbo', 'on', 'off', 'toggle'],
          onSelect: () => {
            setQuery('>turbo ');
          },
        },
        {
          id: 'cmd.copy',
          section: 'Commands',
          label: 'copy — copy url/id/endpoint',
          keywords: ['copy', 'clipboard', 'url', 'endpoint', 'id'],
          onSelect: () => {
            setQuery('>copy ');
          },
        },
        {
          id: 'cmd.nav',
          section: 'Commands',
          label: 'nav — navigate pages',
          keywords: ['nav', 'navigate', 'dashboard', 'blocks'],
          onSelect: () => {
            setQuery('>nav ');
          },
        },
        {
          id: 'cmd.recents',
          section: 'Commands',
          label: 'recents — browse recently viewed (#)',
          keywords: ['recent', 'history', '#'],
          onSelect: () => {
            setQuery('#');
          },
        },
      ];

      if (!commandToken) {
        return commandSuggestions;
      }

      if (commandToken === 'copy') return matching(clipboardActions(), argsText);
      if (commandToken === 'nav') return matching(navigationActions(), argsText);
      if (commandToken !== 'turbo') {
        const matches = matching(commandSuggestions, commandToken);
        return matches.length > 0
          ? matches
          : [
              {
                id: 'cmd.unknown',
                section: 'Commands',
                label: `Unknown command: ${commandToken}`,
                detail: 'Try: turbo, copy, nav',
                onSelect: () => {
                  setQuery('>');
                },
              },
            ];
      }

      if (!configuration?.turbo) {
        const reason = configuration
          ? 'Turbo is disabled by the server'
          : 'Server configuration unavailable';
        return [
          {
            id: 'cmd.turbo.disabled',
            section: 'Server',
            label: reason,
            onSelect: () => {
              showStatus(reason);
            },
          },
        ];
      }

      const options: PaletteItem[] = [
        {
          id: 'cmd.turbo.on',
          section: 'Server',
          label: `Turbo on${turbo ? ' (current)' : ''}`,
          keywords: ['turbo', 'on'],
          onSelect: () => {
            dismissPalette();
            setTurbo(true);
          },
        },
        {
          id: 'cmd.turbo.off',
          section: 'Server',
          label: `Turbo off${turbo ? '' : ' (current)'}`,
          keywords: ['turbo', 'off'],
          onSelect: () => {
            dismissPalette();
            setTurbo(false);
          },
        },
        {
          id: 'cmd.turbo.toggle',
          section: 'Server',
          label: `Turbo toggle (${turbo ? 'on' : 'off'})`,
          keywords: ['turbo', 'toggle'],
          onSelect: () => {
            dismissPalette();
            setTurbo(!turbo);
          },
        },
      ];

      return matching(options, argsText);
    }

    if (inputMode === 'recents') {
      const raw = trimmedStart.slice(1);
      const tokens = tokenize(raw);
      const first = tokens[0]?.toLowerCase() ?? '';

      if (first === 'clear') {
        return [clearRecentsAction];
      }

      const kindFilter = tokens[0] ? normalizeRecentKind(tokens[0]) : null;
      const filterText = (kindFilter ? tokens.slice(1) : tokens).join(' ').trim().toLowerCase();

      const recentItems = recents
        .filter((item) => {
          if (kindFilter && item.kind !== kindFilter) return false;
          if (!filterText) return true;
          const id = item.id.toLowerCase();
          const path = item.path.toLowerCase();
          return id.includes(filterText) || path.includes(filterText);
        })
        .slice(0, 25)
        .map((item) => recentAction(item));

      const backAction: PaletteItem = {
        id: 'recent.back',
        section: 'History',
        label: 'Back to all commands',
        keywords: ['back'],
        onSelect: () => {
          setQuery('');
        },
      };

      return recentItems.length > 0
        ? [...recentItems, clearRecentsAction, backAction]
        : [backAction, clearRecentsAction];
    }

    const trimmed = query.trim();
    const classification = classifySearchQuery(query);
    const baseActions: PaletteItem[] = [
      ...navigationActions(),
      {
        id: 'recent.open',
        section: 'History',
        label: 'Show recently viewed (#)',
        keywords: ['recent', 'history', 'visited', '#'],
        onSelect: () => {
          setQuery('#');
        },
      },
      {
        id: 'cmd.open',
        section: 'Commands',
        label: 'Command mode (>)',
        keywords: ['command', '>'],
        onSelect: () => {
          setQuery('>');
        },
      },
    ];

    const turboActions: PaletteItem[] = configuration?.turbo
      ? [
          {
            id: 'turbo.toggle',
            section: 'Server',
            label: `Toggle Turbo (${turbo ? 'on' : 'off'})`,
            keywords: ['turbo', 'fast', 'libbitcoin'],
            onSelect: () => {
              dismissPalette();
              setTurbo(!turbo);
            },
          },
        ]
      : [];

    const goToActions: PaletteItem[] = (() => {
      if (!trimmed || classification.type === 'unknown' || !classification.value) return [];
      const value = classification.value;
      switch (classification.type) {
        case 'outpoint': {
          const outputIndex = classification.outputIndex;
          if (outputIndex === undefined) return [];
          return [
            {
              id: 'goto.outpoint',
              section: 'Go To',
              label: `Go to output ${String(outputIndex)} of ${formatHash(value, 12)}`,
              detail: `${value}:${String(outputIndex)}`,
              keywords: ['go', 'goto', 'output', 'outpoint', 'transaction', 'txid'],
              onSelect: go(() => transactionOutputPath(value, outputIndex)),
            },
          ];
        }
        case 'block-height': {
          return [
            {
              id: 'goto.blockHeight',
              section: 'Go To',
              label: `Go to block ${value}`,
              keywords: ['go', 'goto', 'block', 'height'],
              onSelect: go(() => blockByHeightPath(value)),
            },
          ];
        }
        case 'hash': {
          return [
            {
              id: 'goto.hash',
              section: 'Go To',
              label: `Look up block or transaction ${formatHash(value, 12)}`,
              detail: value,
              keywords: ['go', 'goto', 'block', 'hash', 'transaction', 'txid'],
              onSelect: go(() => searchPath(value)),
            },
          ];
        }
        case 'address': {
          return [
            {
              id: 'goto.address',
              section: 'Go To',
              label: `Go to address ${value}`,
              keywords: ['go', 'goto', 'address'],
              onSelect: () => {
                dismissPalette();
                const scriptInfo = networkParams
                  ? scriptHashFromAddress(value, networkParams)
                  : null;
                const scriptHash = scriptInfo?.hash ?? null;
                if (network && scriptHash) {
                  rememberLibbitcoinAddressAlias(network, scriptHash, value);
                }
                void navigate(addressPath(scriptHash ?? value), {
                  state: { displayAddress: value },
                });
              },
            },
          ];
        }
        default: {
          return [];
        }
      }
    })();

    const searchAction =
      trimmed && classification.type === 'unknown'
        ? {
            id: 'goto.search',
            section: 'Go To',
            label: `Search for “${trimmed}”`,
            keywords: ['search'],
            onSelect: go(() => searchPath(trimmed)),
          }
        : null;

    const all = [
      ...goToActions,
      ...baseActions,
      ...turboActions,
      ...clipboardActions(),
      ...recents.slice(0, 10).map((item) => recentAction(item)),
      clearRecentsAction,
      ...(searchAction ? [searchAction] : []),
    ];

    return matching(all, query);
  })();

  const clampedActiveIndex = items.length > 0 ? Math.min(activeIndex, items.length - 1) : 0;
  const activeItem = items.at(clampedActiveIndex) ?? null;

  return (
    <div
      className="fixed inset-0 z-50 flex items-start justify-center p-4 pt-24"
      role="dialog"
      aria-modal="true"
      aria-label="Command palette"
    >
      <div
        className="absolute inset-0 bg-black/60 backdrop-blur-sm"
        aria-hidden
        onMouseDown={() => {
          closePalette();
        }}
      />
      <div className="border-accent/30 bg-surface/95 relative w-full max-w-xl overflow-hidden rounded-2xl border shadow-2xl">
        <div className="border-accentSecondary/20 flex items-center gap-3 border-b px-4 py-3">
          <input
            ref={inputRef}
            value={query}
            onChange={(event) => {
              setQuery(event.target.value);
              setActiveIndex(0);
            }}
            onKeyDown={(event) => {
              if (event.key === 'Escape') {
                event.preventDefault();
                closePalette();
                return;
              }
              if (event.key === 'ArrowDown') {
                event.preventDefault();
                if (items.length === 0) return;
                setActiveIndex((prev) => {
                  const next = Math.min(prev, items.length - 1) + 1;
                  return Math.min(items.length - 1, next);
                });
                return;
              }
              if (event.key === 'ArrowUp') {
                event.preventDefault();
                if (items.length === 0) return;
                setActiveIndex((prev) => Math.max(0, Math.min(prev, items.length - 1) - 1));
                return;
              }
              if (event.key === 'Enter') {
                event.preventDefault();
                if (activeItem) {
                  void activeItem.onSelect();
                }
              }
            }}
            placeholder={
              getInputMode(query) === 'command'
                ? 'Commands: >turbo, >copy, >nav'
                : getInputMode(query) === 'recents'
                  ? 'Recents: # tx | # block | # address'
                  : 'Type a command or paste an identifier…'
            }
            className="text-textPrimary placeholder:text-textMuted w-full bg-transparent text-sm outline-none"
            aria-label="Command input"
          />
          <kbd className="text-textMuted border-textMuted/10 bg-inset hidden rounded border px-2 py-1 text-[10px] tracking-wide uppercase sm:block">
            Esc
          </kbd>
        </div>

        <div className="max-h-[60vh] overflow-y-auto">
          {items.length === 0 ? (
            <p className="text-textMuted px-4 py-6 text-sm">No matches.</p>
          ) : (
            <div className="py-2">
              <div className="space-y-1 px-2 pb-2">
                {items.map((item, index) => {
                  const isActive = index === clampedActiveIndex;
                  const previousSection = items[index - 1]?.section;
                  const showSectionHeader = previousSection !== item.section;
                  return (
                    <div key={item.id}>
                      {showSectionHeader ? (
                        <p className="text-accentSecondary px-2 py-2 text-[10px] font-semibold tracking-wide uppercase">
                          {item.section}
                        </p>
                      ) : null}
                      <button
                        type="button"
                        onMouseDown={(event) => {
                          event.preventDefault();
                        }}
                        onMouseEnter={() => {
                          setActiveIndex(index);
                        }}
                        onClick={() => {
                          void item.onSelect();
                        }}
                        className={`flex w-full items-start justify-between gap-3 rounded-lg px-3 py-2 text-left text-sm ${
                          isActive
                            ? 'bg-accentSecondary/20 text-textPrimary'
                            : 'text-textPrimary hover:bg-accentSecondary/10'
                        }`}
                      >
                        <span className="min-w-0 flex-1">
                          <span className="block truncate">{item.label}</span>
                          {item.detail ? (
                            <span className="text-textMuted block truncate text-xs">
                              {item.detail}
                            </span>
                          ) : null}
                        </span>
                      </button>
                    </div>
                  );
                })}
              </div>
            </div>
          )}
        </div>

        <div className="border-accentSecondary/20 flex items-center justify-between gap-3 border-t px-4 py-3 text-xs">
          <p className="text-textMuted">
            <span className="hidden sm:inline">↑↓ to navigate · Enter to run · </span>
            Ctrl/Cmd+K to close
          </p>
          {statusMessage ? <p className="text-accent">{statusMessage}</p> : null}
        </div>
      </div>
    </div>
  );
}
