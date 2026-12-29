import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";
import tailwindcss from "@tailwindcss/vite";
import tsconfigPaths from "vite-tsconfig-paths";
import { embeddedSite } from "../build.mjs";

export default defineConfig({
  ...embeddedSite([tailwindcss(), react(), tsconfigPaths()]),
  publicDir: "../shared",
});
