"""Verify P02's archival migration against its immutable Git baseline.

Run from the repository root: rtk proxy python3 scripts/p02_verify_evidence.py
Only P02's generated audit reports are written; no application or fixture is launched.
"""
import difflib
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / 'docs/evidence/reports'
MANIFEST = OUTPUT / 'P02-migration-manifest.json'
LINK = re.compile(r'\]\((<[^>]+>|[^\s)]+)(?:\s+"[^"]*")?\)')


def digest(data):
    return hashlib.sha256(data).hexdigest()


def anchors(text):
    """GitHub-style heading slugs, ignoring fenced examples."""
    counts, result = {}, set()
    for line in prose_lines(text):
        match = re.match(r'^#{1,6}\s+(.+)', line)
        if not match:
            continue
        title = re.sub(r'\[([^\]]+)\]\([^)]+\)', r'\1', match[1])
        title = re.sub(r'<[^>]*>', '', title)
        slug = re.sub(r'[^\w\- ]', '', title.lower()).strip().replace(' ', '-')
        count = counts.get(slug, 0)
        counts[slug] = count + 1
        result.add(slug + (f'-{count}' if count else ''))
    result.update(re.findall(r'<a\s+(?:name|id)=["\']([^"\']+)', text))
    return result


def prose_lines(text):
    fence = False
    for line in text.splitlines():
        if line.startswith(('```', '~~~')):
            fence = not fence
        elif not fence:
            yield line


def original_path(path):
    if path.startswith('docs/evidence/reports/'):
        return path.replace('docs/evidence/reports/', 'reports/', 1)
    if path.startswith('docs/evidence/'):
        return path.replace('docs/evidence/', 'docs/specs/', 1)
    return path


def broken_links(documents, exists, read):
    broken, checked = [], 0
    for source, text in documents.items():
        for line in prose_lines(text):
            for match in LINK.finditer(line):
                url = match[1].strip('<>')
                parsed = urlsplit(url)
                if parsed.scheme or parsed.netloc or url.startswith('/'):
                    continue
                target = os.path.normpath(str(Path(source).parent / unquote(parsed.path))) if parsed.path else source
                fragment = unquote(parsed.fragment)
                checked += 1
                reason = None
                if not exists(target):
                    reason = 'missing file'
                elif fragment and target.endswith('.md') and fragment not in anchors(read(target)):
                    reason = 'missing anchor'
                if reason:
                    broken.append({'source': source, 'url': url, 'target': target,
                                   'fragment': fragment, 'reason': reason})
    return broken, checked


def stats(paths, read):
    counts = sorted(({'file': p, 'words': len(read(p).split())} for p in paths),
                    key=lambda row: (-row['words'], row['file']))
    return {'files': len(counts), 'words': sum(row['words'] for row in counts),
            'top10': counts[:10]}


def main():
    os.chdir(ROOT)
    manifest = json.loads(MANIFEST.read_text())
    revision = manifest['baseline_revision']
    # Batch one immutable tree read rather than invoking Git for every passage.
    names = subprocess.check_output(['rtk', 'proxy', 'git', 'ls-tree', '-r', '--name-only', revision]).decode().splitlines()
    texts = {}
    for name in names:
        if name.endswith('.md') and not name.startswith('vendor/'):
            texts[name] = subprocess.check_output(['rtk', 'proxy', 'git', 'show', f'{revision}:{name}']).decode()
    errors, comparisons, word_diff = [], [], []
    rewrites = {}
    for row in manifest['link_rewrites']:
        rewrites.setdefault(row['file'], {})[row['before']] = row['after']

    def expected(text, destination):
        mapping = rewrites.get(destination, {})
        def link(match):
            url = match[1]
            angled = url.startswith('<')
            raw = url.strip('<>')
            changed = mapping.get(raw, raw)
            replacement = '<' + changed + '>' if angled else changed
            return match[0].replace(url, replacement, 1)
        text = LINK.sub(link, text)
        if not destination.startswith('docs/evidence/reports/'):
            text = re.sub(r'(?<![\w/(])reports/', 'docs/evidence/reports/', text)
        return text

    for row in manifest['sections']:
        source = texts[row['source']].splitlines(keepends=True)
        original = ''.join(source[row['source_start_line']-1:row['source_end_line']])
        if digest(original.encode()) != row['original_sha256']:
            errors.append('Baseline section hash: ' + row['heading'])
        archive = Path(row['destination']).read_text()
        header = original.splitlines()[0]
        start = archive.index(header + '\n')
        actual = ''.join(archive[start:].splitlines(keepends=True)[:len(original.splitlines())])
        wanted = expected(original, row['destination'])
        # A moved section's terminal blank lines are layout separators, not prose.
        if actual.rstrip() != wanted.rstrip():
            errors.append('Archived passage differs beyond allowed rewrites: ' + row['heading'])
        start_line = archive[:start].count('\n')+1
        pair = {**row, 'destination_start_line': start_line,
                'destination_end_line': start_line+len(actual.splitlines())-1,
                'archived_sha256': digest(actual.encode()),
                'prose_preserved': actual.rstrip() == wanted.rstrip()}
        comparisons.append(pair)
        word_diff.append(f"\n{row['source']}:{row['source_start_line']}-{row['source_end_line']} -> "
                         f"{row['destination']}:{start_line}-{pair['destination_end_line']}\n")
        changed = False
        for op, a, b, c, d in difflib.SequenceMatcher(None, original.split(), actual.split(), autojunk=False).get_opcodes():
            if op != 'equal':
                changed = True
                word_diff.append('[-'+' '.join(original.split()[a:b])+'-]{+'+' '.join(actual.split()[c:d])+'+}\n')
        if not changed:
            word_diff.append('Identical whitespace-separated words.\n')

    # Requirements and other retained paragraphs must still exist, apart from link rewrites.
    retained_paragraphs = 0
    for source in manifest['spec_corpus']:
        if source == 'docs/specs/P02-evidence-archive.md':
            continue  # P02's planning draft becomes its approved specification.
        lines = texts[source].splitlines(keepends=True)
        removed = set()
        for row in manifest['sections']:
            if row['source'] == source:
                removed.update(range(row['source_start_line']-1, row['source_end_line']))
        retained = ''.join(line if n not in removed else '\n' for n, line in enumerate(lines))
        current = Path(source).read_text()
        for paragraph in re.split(r'\n\s*\n', retained):
            if paragraph.strip():
                wanted = expected(paragraph, source).strip()
                retained_paragraphs += 1
                if wanted not in current:
                    errors.append('Retained paragraph missing: ' + source + ': ' + wanted[:100])

    reports = []
    for source, before in manifest['reports'].items():
        destination = 'docs/evidence/' + source
        data = Path(destination).read_bytes()
        after = digest(data)
        allowed = after == before['sha256']
        if source.endswith('.md'):
            allowed = data.decode() == expected(texts[source], destination)
        if not allowed:
            errors.append('Report contents: ' + source)
        reports.append({'source': source, 'destination': destination, **before,
                        'after_sha256': after, 'after_bytes': len(data),
                        'byte_identical': after == before['sha256'], 'allowed_changes_only': allowed})
    if Path('reports').exists():
        errors.append('Old reports directory still exists')
    old_docs = texts
    current_docs = {str(p): p.read_text() for p in Path('.').rglob('*.md')
                    if not any(part in p.parts for part in ['vendor', 'target', '.git', 'graphify-out'])}
    old_broken, old_count = broken_links(old_docs, lambda p: p in names or any(n.startswith(p+'/') for n in names) or (p.startswith('graphify-out/') and Path(p).exists()), lambda p: texts.get(p, ''))
    new_broken, new_count = broken_links(current_docs, lambda p: Path(p).exists(), lambda p: Path(p).read_text())
    old_keys = {(x['source'], x['target'], x['fragment'], x['reason']) for x in old_broken}
    regressions = [x for x in new_broken if (original_path(x['source']), original_path(x['target']), x['fragment'], x['reason']) not in old_keys]
    errors.extend('Link regression: '+json.dumps(x) for x in regressions)
    spec_paths = manifest['spec_corpus']
    evidence = list(Path('docs/evidence').glob('*.md'))
    if sorted(str(p) for p in Path('docs/specs').glob('*.md')) != spec_paths:
        errors.append('Specification corpus changed')
    current_reports = [p for p in OUTPUT.rglob('*') if p.is_file() and not p.name.startswith('P02-')]
    result = {'baseline_revision': revision, 'word_method': manifest['word_method'],
              'before': stats(spec_paths, lambda p: texts[p]),
              'after': stats(spec_paths, lambda p: Path(p).read_text()),
              'archived_sections': len(comparisons), 'retained_paragraphs_verified': retained_paragraphs, 'evidence_markdown': {**stats([str(p) for p in evidence], lambda p: Path(p).read_text()), 'bytes': sum(p.stat().st_size for p in evidence)},
              'reports_before': {'files': len(reports), 'bytes': sum(x['bytes'] for x in reports)},
              'reports_after': {'files': len(current_reports), 'bytes': sum(p.stat().st_size for p in current_reports)},
              'reports_byte_identical': sum(x['byte_identical'] for x in reports),
              'link_checks': {'before': old_count, 'after': new_count, 'preexisting_missing': old_broken,
                              'remaining_missing': new_broken, 'regressions': regressions},
              'passage_comparisons': comparisons, 'report_comparisons': reports, 'errors': errors}
    (OUTPUT / 'P02-verification.json').write_text(json.dumps(result, indent=2)+'\n')
    (OUTPUT / 'P02-word-diff.txt').write_text('P02 moved-passage word diff. Only link destinations and root report paths may change.\n'+''.join(word_diff))
    print(json.dumps({'spec_words_before': result['before']['words'], 'spec_words_after': result['after']['words'], 'archived_sections': len(comparisons), 'reports_byte_identical': result['reports_byte_identical'], 'errors': errors}, indent=2))
    print(f'Links: {old_count} before, {new_count} after; {len(regressions)} regressions; {len(new_broken)} pre-existing missing references remain.')
    raise SystemExit(bool(errors))


if __name__ == '__main__':
    main()
