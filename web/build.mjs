// Both sites emit flat assets. Resolve Vite plugins in the calling site's
// node_modules so each project can still be installed and built independently.
import { licenses, worker_licenses } from './licenses.mjs';
import { onwarn } from './warnings.mjs';

export function embeddedSite(plugins)
{
    return {
        plugins: [...plugins, licenses()],
        worker: {
            plugins: () => [worker_licenses()],
            rollupOptions: { onwarn }
        },
        build: {
            assetsDir: '',
            chunkSizeWarningLimit: 1024,
            rollupOptions: {
                onwarn,
                output: {
                    entryFileNames: 'script.js',
                    chunkFileNames: '[name].js',
                    assetFileNames(asset)
                    {
                        const names = asset.names ?? (asset.name ? [asset.name] : []);
                        return names.some(name => name.endsWith('.css')) ? 'style.css' : '[name].[ext]';
                    }
                }
            }
        }
    };
}
