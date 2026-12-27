"""Reproduce reader, library and mail defects with small local files only."""
from pathlib import Path
import io
import subprocess
import sys
import tempfile
import zipfile
from PIL import Image

cases = []


def case(name, kind, ext, data, expected):
    if isinstance(data, dict):
        stream = io.BytesIO()
        with zipfile.ZipFile(stream, 'w', zipfile.ZIP_DEFLATED) as archive:
            for path, body in data.items():
                archive.writestr(path, body)
        data = stream.getvalue()
    if isinstance(data, str):
        data = data.encode()
    cases.append((name, f'{len(cases)+1:03}-{kind}.{ext}', data, expected))


def html(name, body, expected):
    case(name, 'text', 'html', body, expected)


html('comparison swallows following prose', '5 < 6 and 7 > 3', '5 < 6 and 7 > 3')
html('script comparison hides rest of chapter', 'A<script>if(a<b) f()</script>B', 'AB')
html('implicit head end loses body', '<head><title>T</title><body>Story', 'Story')
html('standalone document title leaks into text', '<title>Title</title>Story', 'Story')
html('nested template exposes inner markup', 'A<template><template>X</template>Y</template>B', 'AB')
html('hidden attribute ignored', 'A<span hidden>private</span>B', 'AB')
html('preformatted indentation collapsed', '<pre>A  B\n  C</pre>', 'A  B\n  C')
html('extra blank lines between paragraphs', '<p>A</p><p>B</p>', 'A\nB')
html('adjacent table cells merged', '<tr><th>A</th><td>B</td></tr>', 'A\tB')
html('lower level heading merged with paragraph text', 'A<h4>B</h4>C', 'A\nB\nC')
html('definition term joined to definition', '<dl><dt>A</dt><dd>B</dd></dl>', 'A\nB')
html('quotation boundary lost', 'A<blockquote>B</blockquote>C', 'A\nB\nC')
html('thematic break merges words', 'A<hr>B', 'A\nB')
html('image text alternative missing', 'A<img alt="B &amp; C">D', 'AB & CD')
html('custom element name clipped at hyphen', 'A<script-note>B</script-note>C', 'ABC')
html('unescaped ampersand consumes adjacent reference', 'A&B&amp;C', 'A&B&C')
html('typographic named references shown as code', '&ldquo;Hej&rdquo;&mdash;Å', '“Hej”—Å')
html('numeric reference missing optional semicolon', 'A&#65!B', 'AA!B')
html('nonbreaking space collapsed', 'A&nbsp; B', 'A\xa0 B')
html('invalid Unicode scalar silently disappears', 'A&#xD800;B', 'A�B')
html('malformed numeric reference loses literal text', 'A&#xzz;B', 'A&#xzz;B')
html('legacy numeric punctuation maps to control', 'A&#128;B', 'A€B')
html('textarea markup interpreted as tags', '<textarea>a<b>c</textarea>', 'a<b>c')
html('unquoted attribute apostrophe swallows body', "<span title=O'Brien>Story</span>", 'Story')
html('source indentation left at line end', 'A   <br>  B', 'A\nB')
html('collapsed details expose hidden answer', '<details><summary>Q</summary>A</details>', 'Q')
html('legacy ampersand reference before space', 'A &amp B', 'A & B')
html('ruby fallback parentheses duplicate pronunciation', '<ruby>A<rp>(</rp><rt>B</rt><rp>)</rp></ruby>', 'AB')


def rtf(name, body, expected):
    case(name, 'text', 'rtf', r'{\rtf1\ansi ' + body + '}', expected)


rtf('smart quotes disappear', r'\ldblquote Hi\rdblquote', '“Hi”')
rtf('apostrophes disappear in contractions', r'don\rquote t', 'don’t')
rtf('nonbreaking hyphen dropped', r'A\_B', 'A‑B')
rtf('discretionary hyphen dropped', r'A\-B', 'A­B')
rtf('nonbreaking space becomes breakable', r'A\~B', 'A\xa0B')
rtf('fixed width spacing commands ignored', r'A\emspace B\enspace C\qmspace D', 'A\u2003B\u2002C\u2005D')
rtf('bidirectional marks dropped', r'A\ltrmark B\rtlmark C', 'A\u200eB\u200fC')
rtf('joiners lost in complex scripts', r'A\zwj B\zwnj C', 'A\u200dB\u200cC')
rtf('page boundary merges words', r'A\page B', 'A\nB')
rtf('section boundary merges words', r'A\sect B', 'A\nB')
rtf('nested table loses structure', r'A\nestcell B\nestrow C', 'A\tB\nC')
rtf('escaped newline dropped', 'A\\\r\nB', 'A\nB')
rtf('hidden character runs visible', r'A\v private\v0 B', 'AB')
rtf('plain formatting fails to reset visibility', r'A\v private\plain B', 'AB')
rtf('revision deletions included', r'A{\deleted old}B', 'AB')
rtf('first page header leaks into body', r'{\headerf first}A', 'A')
rtf('facing page footer leaks into body', r'A{\footerl left}', 'A')
rtf('comment metadata leaks into prose', r'A{\annotation note}B', 'AB')
rtf('file table paths mistaken for text', r'{\filetbl{\file sample.doc}}A', 'A')
rtf('index entry duplicated in prose', r'A{\xe index}B', 'AB')
rtf('Unicode fallback skips next group', r'\u945{B}C', 'αBC')
rtf('fallback control word replaces following letter', r'\u945\emdash B', 'αB')
rtf('binary fallback consumes real text', r'\u945\bin2 xxB', 'αB')
rtf('Shift-JIS hex pair decoded byte by byte', r"\ansicpg932 \'82\'a0", 'あ')
rtf('UTF-8 multi-byte literals corrupted', r'\ansicpg65001 café', 'café')
rtf('code page change escapes group', r"{\ansicpg1251 \'e0}\'e0", 'аà')
rtf('Mac Roman interpreted as Windows Western', r"\mac \'8e", 'é')
rtf('unpaired surrogate makes entire text unreadable', r'A\u-10179?B', 'A�B')
rtf('out-of-range Unicode wraps into ASCII', r'A\u65601?B', 'A�B')
case('data after root leaks into text', 'text', 'rtf', r'{\rtf1 Story}garbage', 'Story')

word = 'http://schemas.openxmlformats.org/wordprocessingml/2006/main'
mc = 'http://schemas.openxmlformats.org/markup-compatibility/2006'


def doc(name, body, expected, target='word/document.xml'):
    xml = f'<w:document xmlns:w="{word}" xmlns:mc="{mc}"><w:body>{body}</w:body></w:document>'
    rel = 'http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument'
    case(name, 'text', 'docx', {target: xml, '_rels/.rels':
         f'<Relationships><Relationship Type="{rel}" Target="{target}"/></Relationships>'}, expected)


def run(body):
    return '<w:p><w:r>' + body + '</w:r></w:p>'


a, b = '<w:t>A</w:t>', '<w:t>B</w:t>'
doc('carriage return omitted', run(a+'<w:cr/>'+b), 'A\nB')
doc('Word hard hyphen omitted', run(a+'<w:noBreakHyphen/>'+b), 'A‑B')
doc('Word soft hyphen omitted', run(a+'<w:softHyphen/>'+b), 'A­B')
doc('absolute tab omitted', run(a+'<w:ptab w:alignment="right"/>'+b), 'A\tB')
doc('tab stop definitions appear as content', run(a)+'<w:p><w:pPr><w:tabs><w:tab w:pos="600"/></w:tabs></w:pPr><w:r>'+b+'</w:r></w:p>', 'A\nB')
doc('moved text shown twice', '<w:moveFrom>'+run(a)+'</w:moveFrom><w:moveTo>'+run(a)+'</w:moveTo>', 'A')
doc('hidden run displayed', '<w:p><w:r><w:rPr><w:vanish/></w:rPr>'+a+'</w:r><w:r>'+b+'</w:r></w:p>', 'B')
doc('alternate layout duplicates text', '<mc:AlternateContent><mc:Choice Requires="x" xmlns:x="urn:x">'+run(a)+'</mc:Choice><mc:Fallback>'+run(b)+'</mc:Fallback></mc:AlternateContent>', 'B')
doc('equation content missing', run(a)+'<m:oMath xmlns:m="http://schemas.openxmlformats.org/officeDocument/2006/math"><m:r><m:t>x</m:t></m:r></m:oMath>', 'A\nx')
doc('table columns split across lines', '<w:tbl><w:tr><w:tc>'+run(a)+'</w:tc><w:tc>'+run(b)+'</w:tc></w:tr></w:tbl>', 'A\tB')
doc('empty paragraph lost', run(a)+'<w:p/>'+run(b), 'A\n\nB')
doc('nondefault main part ignored', run(a), 'A', 'parts/main.xml')
case('nested fake document treated as main part', 'text', 'docx',
     {'word/document.xml': f'<root xmlns:w="{word}"><w:document><w:body>{run(a)}</w:body></w:document></root>'}, '')


def container(path):
    return f'<container><rootfiles><rootfile full-path="{path}"/></rootfiles></container>'


def epub(name, kind, opf, expected, extras=None, path='OPS/book.opf', roots=None):
    data = {'META-INF/container.xml': roots or container(path), path: '<package>'+opf+'</package>'}
    case(name, kind, 'epub', {**data, **(extras or {})}, expected)


def meta(name, data, expected):
    epub(name, 'details', '<metadata>'+data+'</metadata>', expected)


meta('subtitle replaces primary title', '<title>Book</title><title>Subtitle</title>', 'Book|||0')
meta('empty title captures unrelated metadata', '<title/><language>sv</language>', '|||0')
meta('metadata padding breaks display', '<title>  Book  </title><creator> Writer </creator>', 'Book|Writer||0')
meta('inline markup truncates metadata', '<title>One <i>two</i> three</title>', 'One two three|||0')
epub('nonmetadata title overrides book title', 'details', '<metadata><title>Book</title></metadata><guide><title>Navigation</title></guide>', 'Book|||0')
meta('metadata truncates surrogate pair', '<title>'+'a'*511+'📚</title>', 'a'*511+'|||0')
case('partial XML applied as complete metadata', 'details', 'docx', {'docProps/core.xml': '<properties><title>Partial</title>'}, '|||0')
case('page count accepts trailing junk', 'details', 'docx', {'docProps/app.xml': '<properties><Pages>12x</Pages></properties>'}, '|||0')
case('extended properties override core fields', 'details', 'docx', {'docProps/app.xml': '<properties><title>Wrong</title></properties>', 'docProps/core.xml': '<properties><title>Right</title></properties>'}, 'Right|||0')
case('custom core properties location missed', 'details', 'docx', {'_rels/.rels': '<Relationships><Relationship Type="http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties" Target="/custom/core.xml"/></Relationships>', 'custom/core.xml': '<properties><title>Book</title></properties>'}, 'Book|||0')

pic = io.BytesIO()
Image.new('RGB', (40, 60), 'teal').save(pic, format='PNG')
png = pic.getvalue()
art = {'OPS/pic.png': png}
guide = '<guide><reference type="cover" href="page.xhtml"/></guide>'
epub('guide points directly at picture', 'cover', guide.replace('page.xhtml', 'pic.png'), '146x220', art)
epub('EPUB 2 cover id references wrapper page', 'cover', '<metadata><meta name="cover" content="c"/></metadata><manifest><item id="c" href="page.xhtml" media-type="application/xhtml+xml"/></manifest>', '146x220', {**art, 'OPS/page.xhtml': '<html><img src="pic.png"/></html>'})
epub('guide stops at missing decoration', 'cover', guide, '146x220', {**art, 'OPS/page.xhtml': '<html><img src="missing.png"/><img src="pic.png"/></html>'})
epub('broken guide XML used as a valid cover', 'cover', guide, '', {**art, 'OPS/page.xhtml': '<html><img src="pic.png"/>'})
epub('whitespace around cover URL breaks lookup', 'cover', '<manifest><item properties="cover-image" href=" pic.png "/></manifest>', '146x220', art)
epub('SVG cover wrapper not followed', 'cover', '<manifest><item properties="cover-image" media-type="image/svg+xml" href="cover.svg"/></manifest>', '146x220', {**art, 'OPS/cover.svg': '<svg><image href="pic.png"/></svg>'})
case('custom Word thumbnail location missed', 'cover', 'docx', {'_rels/.rels': '<Relationships><Relationship Type="http://schemas.openxmlformats.org/package/2006/relationships/metadata/thumbnail" Target="custom/art.png"/></Relationships>', 'custom/art.png': png}, '146x220')
spine = '<manifest><item id="a" href="a.xhtml"/></manifest><spine><itemref idref="a"/></spine>'
chapter = {'OPS/a.xhtml': '<html/>'}
epub('directory ending in two dots falsely rejected', 'epub', spine, 'OPS/book.opf', {**chapter, 'images../a.png': png})
epub('item reference outside spine accepted', 'epub', '<metadata><itemref/></metadata>', '')
epub('unresolved spine item accepted', 'epub', '<spine><itemref idref="missing"/></spine>', '')
epub('non-OPF root selected before book', 'epub', spine, 'OPS/book.opf', chapter, roots=container('OPS/book.opf').replace('<rootfiles>', '<rootfiles><rootfile full-path="another.pdf" media-type="application/pdf"/>'))

def smtp(host='smtp.example.org', auth='password-cleartext', port='465'):
    return (f'<outgoingServer type="smtp"><hostname>{host}</hostname><port>{port}</port>'
            f'<socketType>SSL</socketType><username>%EMAILADDRESS%</username>'
            f'<authentication>{auth}</authentication></outgoingServer>')


def mail(name, servers, expected):
    case(name, 'mail', 'xml', '<clientConfig><emailProvider>'+servers+'</emailProvider></clientConfig>', expected)


server = 'smtp.example.org:465'
mail('invalid server hides working alternative', smtp('bad..example.org')+smtp(), server)
mail('split authentication text ignored', smtp(auth='password-<![CDATA[cleartext]]>'), server)
mail('XML field padding prevents setup', smtp(port=' 465 '), server)
mail('duplicate ports combined into different port', smtp(port='4</port><port>65'), '')
mail('nested provider extension treated as settings', smtp().replace('<hostname>', '<extra><hostname>').replace('</hostname>', '</hostname></extra>'), '')
case('OAuth-only alternative overwrites password instructions', 'help', 'xml', '<provider>'+smtp()+smtp(auth='OAuth2')+'</provider>', 'Email server found: smtp.example.org. Use the password for your sender email account.')
case('CRLF history loses duplicate warning', 'history', 'tsv', 'abc\treader@example.org\t2026-01-01T00:00:00Z\tname.epub\taccepted\r\n', 'yes')
case('damaged history record triggers false duplicate', 'history', 'tsv', 'abc\treader@example.org\taccepted\n', 'no')

# Additional preservation checks.
html('explicit line breaks retained', 'A<br><br>B', 'A\n\nB')
html('unknown entity preserved', 'A&unknown;B', 'A&unknown;B')
html('non-BMP reference preserved', 'A&#x1F4DA;B', 'A📚B')
rtf('paired surrogate text intact', r'\u-10179?\u-8998?', '📚')
rtf('field result intact', r'{\field{\*\fldinst DATE}{\fldrslt Today}}', 'Today')
doc('visible false-valued vanish', '<w:p><w:r><w:rPr><w:vanish w:val="0"/></w:rPr>'+a+'</w:r></w:p>', 'A')
mail('multiple authentication methods supported', smtp(auth='OAuth2</authentication><authentication>password-cleartext'), server)


rtf('page layout does not hide body', r'\headery720\footery720 Story', 'Story')
html('reference spans source window', 'x'*32766+'&amp;Y', 'x'*32766+'&Y')
html('closed tags inside comments ignored', 'A<!-- </p> -->B', 'AB')
html('explicitly open details visible', '<details open><summary>Q</summary>A</details>', 'Q\nA')
html('formatted text in nested elements', '<p>A <b>B <i>C</i></b> D</p>', 'A B C D')
rtf('valid binary data with braces', r'A{\pict\bin3 {}}}B', 'AB')
case('strict Word namespace preserved', 'text', 'docx', {'word/document.xml': f'<w:document xmlns:w="http://purl.oclc.org/ooxml/wordprocessingml/main"><w:body>{run(a)}</w:body></w:document>'}, 'A')
epub('resource parent traversal rejected', 'epub', spine, '', {**chapter, 'x/../a': 'bad'})
epub('percent-encoded spine path', 'epub', spine.replace('a.xhtml','a%20b.xhtml'), 'OPS/book.opf', {'OPS/a b.xhtml':'<html/>'})
case('external relationship not followed', 'text', 'docx', {'_rels/.rels': '<Relationships><Relationship Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" TargetMode="External" Target="https://example.invalid/main.xml"/></Relationships>'}, '')


def main():
    probe = Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]/'build/Release/regression_probe.exe'
    with tempfile.TemporaryDirectory(prefix='books-check-') as folder:
        root = Path(folder)
        for _, filename, data, _ in cases:
            (root/filename).write_bytes(data)
        subprocess.run([probe, root], check=True, timeout=60)
        failures = 0
        for name, filename, _, expected in cases:
            actual = (root/(filename+'.out')).read_text(encoding='utf-8')
            if '-text.' in filename:
                actual = actual.strip('\n')
            if actual != expected:
                failures += 1
                print(f'{filename} {name}: {ascii(actual)[:90]} expected {ascii(expected)[:90]}')
        print(f'{len(cases)-failures}/{len(cases)} passed')
        return int(bool(failures))


if __name__ == '__main__':
    sys.exit(main())
