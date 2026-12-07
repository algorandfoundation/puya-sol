// @ts-check
import { defineConfig } from "astro/config";
import starlight from "@astrojs/starlight";
import starlightLinksValidator from "starlight-links-validator";
import starlightLlmsTxt from "starlight-llms-txt";
import relativeMarkdownLinks from "astro-rehype-relative-markdown-links";
import { unified } from "@astrojs/markdown-remark";
import mermaid from "astro-mermaid";

// Pages are plain Markdown (title in frontmatter; tables, fenced code; no `:::` asides
// or MDX) with relative `.md` links, so they read the same on GitHub and to LLMs.
export default defineConfig({
  site: "https://algorandfoundation.github.io",
  base: "/puya-sol",
  outDir: "../build/docs-site",
  markdown: {
    processor: unified({
      rehypePlugins: [[relativeMarkdownLinks, { collectionBase: false, trailingSlash: "always", base: "/puya-sol" }]],
    }),
  },
  integrations: [
    // Before Starlight: ```mermaid blocks render in the browser; the sources stay plain text.
    mermaid({
      autoTheme: true,
      // natural size: wide diagrams scroll instead of shrinking their text
      mermaidConfig: { flowchart: { useMaxWidth: false }, sequence: { useMaxWidth: false, actorMargin: 20, width: 120, wrap: true } },
    }),
    starlight({
      title: "Algorand Solidity",
      logo: { src: "./src/assets/logo.svg" },
      favicon: "/favicon.svg",
      customCss: ["./src/styles/custom.css"],
      lastUpdated: true,
      description: "Solidity to AVM compiler (puya-sol)",
      social: [{ icon: "github", label: "GitHub", href: "https://github.com/algorandfoundation/puya-sol" }],
      editLink: { baseUrl: "https://github.com/algorandfoundation/puya-sol/edit/main/docs/" },
      // llms-small.txt: the user pages only (getting started, reference, EVM divergences).
      plugins: [starlightLinksValidator(), starlightLlmsTxt({ rawContent: true, exclude: ["internals/**", "contributing/**"] })],
      sidebar: [
        { label: "Getting started", items: ["getting-started/building", "getting-started/first-contract",
          "getting-started/compiling", "getting-started/deploying", "getting-started/calling-and-testing"] },
        { label: "Reference", items: ["reference/cli", "reference/options", "reference/avm-library",
          "reference/logic-signatures", "reference/costs-and-limits", "reference/known-limitations",
          "reference/security-considerations", "reference/glossary"] },
        { label: "EVM divergences", items: [
          "evm", "evm/compiler-enforcement", "evm/seed-and-calldata", "evm/application-addresses",
          "evm/address-width", "evm/address-identity-evm", "evm/address-words-arc4", "evm/arc4-overloads", "evm/arc4-selectors",
          "evm/transient-words", "evm/buffers-precompiles-calls", "evm/inline-yul-boundary", "evm/wire-conventions", "evm/costs-the-escrow-pays", "evm/transient-storage-scope", "evm/other-entries"] },
        { label: "Internals", items: ["internals/architecture", "internals/repository-layout",
          "internals/memory-model", "internals/storage-format", "internals/calls-and-delegation"] },
        { label: "Contributing", items: ["contributing", "contributing/testing", "contributing/chainwide-replays", "contributing/security"] },
      ],
    }),
  ],
});
