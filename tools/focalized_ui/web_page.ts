import { startFocalPage } from './web_runtime.js';

const canvas = document.querySelector<HTMLCanvasElement>('#focal');
const status = document.querySelector<HTMLElement>('#status');
if (!canvas || !status) throw Error('The FocalUI page is missing its canvas or status element');

try {
  const loader = await import(new URL(import.meta.url.replace(/\.page\.js$/, '.wasm.js')).href);
  await startFocalPage(canvas, loader.default, status);
} catch (error) {
  status.dataset.state = 'error';
  status.textContent = error instanceof Error ? error.message : String(error);
  console.error(error);
}
