/** The message the native wallet posts to the admin site that opened it. */
export const WALLET_READY = 'libbitcoin-wallet-ready';

/** The message the admin site answers with, its configured accounts. */
export const WALLET_ACCOUNTS = 'libbitcoin-wallet-accounts';

/** The descriptors of named wallet accounts, in order, each once. */
export function walletAccounts(accounts: Readonly<Record<string, string>>): string[] {
  return [...new Set(Object.values(accounts))];
}

/** The answer to a wallet ready message, or null for any other message. */
export function walletAnswer(data: unknown, accounts: readonly string[]) {
  const ready = typeof data === 'object' && data !== null && (data as { type?: unknown }).type === WALLET_READY;
  return ready ? { type: WALLET_ACCOUNTS, accounts: [...accounts] } : null;
}

/** Open the native wallet, posting it the configured accounts when it is ready. */
export function openWallet(explorer: string, accounts: readonly string[]): void {
  const origin = new URL(explorer).origin;
  const target = window.open(`${explorer}/v1/wallet`, '_blank');
  if (!target) return;
  const answer = (event: MessageEvent) => {
    if (event.source !== target || event.origin !== origin) return;
    const message = walletAnswer(event.data, accounts);
    if (!message) return;
    window.removeEventListener('message', answer);
    target.postMessage(message, origin);
  };
  window.addEventListener('message', answer);
}
