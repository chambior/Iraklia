/// <reference types="vitest/config" />
import { defineConfig } from "vite";

export default defineConfig({
  // Chemins relatifs : le build se sert depuis n'importe quel sous-dossier derrière le reverse proxy.
  base: "./",
  build: { outDir: "dist", sourcemap: true },
  test: { environment: "happy-dom", include: ["test/**/*.test.ts"] },
});
