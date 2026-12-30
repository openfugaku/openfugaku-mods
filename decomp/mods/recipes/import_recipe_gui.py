#!/usr/bin/env python3
"""A small window around import_recipe.py: paste recipe links or text,
check the converted files, and save them to an SD card.

    python import_recipe_gui.py

Uses only the Python standard library (Tkinter). The conversion, credits and
camera range mapping are import_recipe.py's; see its docstring.
"""
from __future__ import annotations

import importlib.util
import queue
import re
import sys
import threading
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk
from tkinter import font as tkfont

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('import_recipe', HERE / 'import_recipe.py')
ir = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = ir
spec.loader.exec_module(ir)

URL = re.compile(r'^https?://\S+$')


def sources_from(text: str, source_url: str = '') -> list[tuple[str, str | None, str]]:
    """(label, data or None to fetch, url) for the input box: one URL per line,
    or else the whole box as pasted recipe text."""
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    if lines and all(URL.match(line) for line in lines):
        return [(line, None, line) for line in lines]
    return [(source_url or 'pasted text', text, source_url)] if lines else []


class App(ttk.Frame):
    def __init__(self, root: tk.Tk):
        super().__init__(root, padding=10)
        self.root = root
        self.results: list[ir.Result] = []
        self.finished: queue.Queue = queue.Queue()   # worker -> window; Tk is not thread-safe
        self.files: list[tuple[str, str, str]] = []     # opened saved pages
        root.title('Recipe importer')
        root.minsize(820, 560)
        self.grid(sticky='nsew')
        root.columnconfigure(0, weight=1)
        root.rowconfigure(0, weight=1)
        self.columnconfigure(0, weight=1)

        # Input
        source = ttk.LabelFrame(self, text='Recipe pages (one link per line) or pasted recipe text', padding=6)
        source.grid(row=0, column=0, sticky='nsew')
        source.columnconfigure(1, weight=1)
        self.input = tk.Text(source, height=6, wrap='word', undo=True)
        self.input.grid(row=0, column=0, columnspan=4, sticky='nsew')
        ttk.Label(source, text='Source link for pasted text:').grid(row=1, column=0, sticky='w', pady=(6, 0))
        self.source_url = tk.StringVar()
        ttk.Entry(source, textvariable=self.source_url).grid(row=1, column=1, sticky='ew', pady=(6, 0), padx=4)
        ttk.Button(source, text='Open saved page…', command=self.open_file).grid(row=1, column=2, pady=(6, 0))
        self.opened = tk.StringVar()
        ttk.Label(source, textvariable=self.opened, foreground='gray').grid(row=1, column=3, padx=4, pady=(6, 0))

        # Options
        options = ttk.LabelFrame(self, text='Options', padding=6)
        options.grid(row=1, column=0, sticky='ew', pady=8)
        self.name, self.author = tk.StringVar(), tk.StringVar()
        self.protected, self.strict, self.force = tk.BooleanVar(), tk.BooleanVar(), tk.BooleanVar()
        ttk.Label(options, text='Name:').grid(row=0, column=0)
        ttk.Entry(options, textvariable=self.name, width=24).grid(row=0, column=1, padx=4)
        ttk.Label(options, text='Author:').grid(row=0, column=2)
        ttk.Entry(options, textvariable=self.author, width=24).grid(row=0, column=3, padx=4)
        ttk.Checkbutton(options, text='Protected', variable=self.protected).grid(row=0, column=4, padx=6)
        ttk.Checkbutton(options, text='Exact values only', variable=self.strict).grid(row=0, column=5, padx=6)
        ttk.Label(options, text='Name and Author apply to a single recipe; leave empty to use the page.',
                  foreground='gray').grid(row=1, column=0, columnspan=6, sticky='w')
        self.convert_button = ttk.Button(options, text='Convert', command=self.convert)
        self.convert_button.grid(row=0, column=6, padx=(12, 0))

        # Results
        panes = ttk.PanedWindow(self, orient='horizontal')
        panes.grid(row=2, column=0, sticky='nsew')
        self.rowconfigure(2, weight=1)
        left = ttk.Frame(panes)
        left.rowconfigure(0, weight=1)
        left.columnconfigure(0, weight=1)
        # Size rows and columns from the font so they hold at any display scale.
        font = tkfont.nametofont('TkDefaultFont')
        ttk.Style(root).configure('Treeview', rowheight=font.metrics('linespace') + 6)
        self.table = ttk.Treeview(left, columns=('file', 'name', 'film', 'status'), show='headings', height=10)
        for column, title, sample in (('file', 'File', 'WWWWWWWW.JSN'), ('name', 'Recipe', 'Kodak Portra 800 v2'),
                                      ('film', 'Film', 'Nostalgic Negative'), ('status', 'Status', '10 change(s)')):
            self.table.heading(column, text=title)
            self.table.column(column, width=font.measure(sample) + 16, stretch=column == 'name')
        self.table.grid(row=0, column=0, sticky='nsew')
        self.table.bind('<<TreeviewSelect>>', self.show)
        panes.add(left, weight=1)
        self.preview = tk.Text(panes, width=48, wrap='word', state='disabled', font=('Consolas', 9))
        panes.add(self.preview, weight=1)

        # Destination
        dest = ttk.LabelFrame(self, text='Save to SD card or folder', padding=6)
        dest.grid(row=3, column=0, sticky='ew', pady=(8, 0))
        dest.columnconfigure(1, weight=1)
        ttk.Button(dest, text='Choose card…', command=self.choose_card).grid(row=0, column=0)
        self.destination = tk.StringVar()
        ttk.Label(dest, textvariable=self.destination).grid(row=0, column=1, sticky='w', padx=6)
        ttk.Checkbutton(dest, text='Overwrite', variable=self.force).grid(row=0, column=2, padx=6)
        self.save_button = ttk.Button(dest, text='Save files', command=self.save, state='disabled')
        self.save_button.grid(row=0, column=3)
        self.out: Path | None = None

        self.status = tk.StringVar(value='Paste recipe links, then Convert.')
        ttk.Label(self, textvariable=self.status, foreground='gray').grid(row=4, column=0, sticky='w', pady=(6, 0))

    # --- input -------------------------------------------------------------

    def open_file(self):
        path = filedialog.askopenfilename(title='Saved recipe page or text',
                                          filetypes=[('Pages and text', '*.html *.htm *.txt'), ('All', '*.*')])
        if path:
            data = Path(path).read_text(encoding='utf-8', errors='replace')
            self.files.append((Path(path).name, data, self.source_url.get().strip()))
            self.opened.set(f'{len(self.files)} file(s) opened')

    def options(self, count: int) -> ir.Options:
        single = count == 1
        return ir.Options(name=(self.name.get().strip() or None) if single else None,
                          author=self.author.get().strip() or None,
                          protected=self.protected.get(), strict=self.strict.get())

    # --- convert -----------------------------------------------------------

    def convert(self):
        sources = sources_from(self.input.get('1.0', 'end'), self.source_url.get().strip()) + self.files
        if not sources:
            self.status.set('Nothing to convert: paste links or recipe text, or open a saved page.')
            return
        self.convert_button.state(['disabled'])
        self.status.set(f'Converting {len(sources)} source(s)…')
        threading.Thread(target=self.work, args=(sources, self.options(len(sources))), daemon=True).start()
        self.root.after(100, self.poll)

    def poll(self):
        try:
            self.done(self.finished.get_nowait())
        except queue.Empty:
            self.root.after(100, self.poll)

    def work(self, sources, options):
        results, taken = [], set()
        for label, data, url in sources:
            try:
                data = ir.fetch(url) if data is None else data
            except OSError as e:
                results.append(ir.Result(label, error=f'could not read the page: {e}'))
                continue
            results += ir.convert(label, data, url, options, taken)
        self.finished.put(results)

    def done(self, results):
        self.results = results
        self.files.clear()
        self.opened.set('')
        self.table.delete(*self.table.get_children())
        for index, r in enumerate(results):
            status = r.error or (f'{len(r.notes)} change(s)' if r.notes else 'exact')
            doc = r.doc or {}
            self.table.insert('', 'end', iid=str(index), values=(
                f'{r.stem}.JSN' if r.stem else '—', doc.get('name', r.label), doc.get('film_simulation', ''),
                status))
        good = sum(1 for r in results if not r.error)
        self.status.set(f'{good} of {len(results)} recipe(s) ready. Select one to check it.')
        self.convert_button.state(['!disabled'])
        self.update_save()
        if results:
            self.table.selection_set('0')

    def show(self, _event=None):
        selected = self.table.selection()
        if not selected:
            return
        r = self.results[int(selected[0])]
        lines = []
        if r.error:
            lines.append(f'Not converted: {r.error}\n')
        if r.notes:
            lines.append('Changed for the camera:\n' + '\n'.join(f'  • {n}' for n in r.notes) + '\n')
        if r.doc:
            lines.append(r.text)
        self.preview.configure(state='normal')
        self.preview.delete('1.0', 'end')
        self.preview.insert('1.0', '\n'.join(lines))
        self.preview.configure(state='disabled')

    # --- save --------------------------------------------------------------

    def choose_card(self):
        folder = filedialog.askdirectory(title='SD card (its root) or a folder for the files')
        if not folder:
            return
        path = Path(folder)
        # A card root, FUJIMOD or RECIPES folder means the card; anything else is a plain folder.
        on_card = (path / 'FUJIMOD').is_dir() or path.name.upper() in ('FUJIMOD', 'RECIPES') or path == Path(path.anchor)
        self.out = ir.card_recipes_dir(path) if on_card else path
        count = ir.catalog_count(self.out)
        self.destination.set(f'{self.out}  ({count} recipe file(s) on the card)' if on_card else str(self.out))
        self.update_save()

    def update_save(self):
        ready = self.out is not None and any(not r.error for r in self.results)
        self.save_button.state(['!disabled'] if ready else ['disabled'])

    def save(self):
        good = [r for r in self.results if not r.error]
        if ir.catalog_count(self.out) + len(good) > ir.CATALOG_LIMIT and not messagebox.askyesno(
                'Recipe importer', f'The camera lists at most {ir.CATALOG_LIMIT} recipe files. Save anyway?'):
            return
        saved, skipped = 0, []
        for r in good:
            try:
                ir.save(r, self.out, self.force.get())
                saved += 1
            except FileExistsError:
                skipped.append(f'{r.stem}.JSN')
            except OSError as e:
                skipped.append(f'{r.stem}.JSN ({e})')
        message = f'Saved {saved} file(s) to {self.out}.'
        if skipped:
            message += f' Skipped {len(skipped)} (existing files need Overwrite): ' + ', '.join(skipped)
        self.status.set(message)


def sharp_on_windows():
    """Render at the display's scale instead of a blurry bitmap stretch."""
    if sys.platform == 'win32':
        try:
            import ctypes
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except (AttributeError, OSError):
            pass


def main() -> int:
    sharp_on_windows()
    root = tk.Tk()
    App(root)
    root.mainloop()
    return 0


if __name__ == '__main__':
    sys.exit(main())
