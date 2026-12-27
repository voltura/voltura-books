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



# 0.1.11 — HTML text and layout
html('omitted head end hides bare body text', '<head><title>T</title>Story', 'Story')
html('hidden paragraph hides a following section', '<p hidden>X<section>Story</section>', 'Story')
html('omitted definition end inherits hidden term', '<dl><dt hidden>X<dd>Story</dl>', 'Story')
html('row with omitted cell end stays separate', '<table><tr><td>A<tr><td>B</table>', 'A\nB')
html('omitted cell end loses tab under inline formatting', '<table><tr><td><b>A<td>B</tr></table>', 'A\tB')
html('option labels run together', '<select><option>Red<option>Blue</select>', 'Red\nBlue')
html('closed dialog leaks into body', 'A<dialog>Secret</dialog>B', 'AB')
html('fallback video markup leaks into prose', 'A<video controls>Upgrade browser</video>B', 'AB')
html('hidden paragraph with implied list close hides next item', '<ul><li hidden><p>X<li>Y</ul>', 'Y')
html('hidden colgroup hides table data', '<table><colgroup hidden><col><tbody><tr><td>A</table>', 'A')
html('new table section inherits visibility from omitted tbody end', '<table><tbody hidden><tr><td>X<tbody><tr><td>A</table>', 'A')
html('fieldset and legend run into contents', 'A<fieldset><legend>B</legend>C</fieldset>D', 'A\nB\nC\nD')
html('block before explicit break loses empty line', '<p>A</p><br>B', 'A\n\nB')
html('caption merges with first cell', '<table><caption>A</caption><td>B</td></table>', 'A\nB')
html('duplicate alt attribute displays both values', '<img alt="map" ALT="other">', 'map')
html('entity followed by text misses longest legacy prefix', 'A&ampB', 'A&B')
html('legacy Latin-1 reference without semicolon lost', 'caf&eacute!', 'café!')
html('unrecognized HTML5 punctuation name', 'A&hyphen;B', 'A‐B')
html('two-code-point math reference flattened', 'A&NotEqualTilde;B', 'A≂̸B')
html('astral named reference lost', '&Afr;', '𝔄')
html('attribute equals sign misinterpreted as entity delimiter', '<img alt="x&amp=y">', 'x&amp=y')
html('comment alternate close swallows chapter', 'A<!-- test --!>B', 'AB')
html('unterminated image tag displays partial alternative', 'A<img alt="B', 'A')
html('bogus closing break loses line boundary', 'A</br>B', 'A\nB')
html('nested summary exposes collapsed details child', '<details><summary>A</summary><summary>B</summary></details>', 'A')
html('image submit button loses its label', '<input type="image" alt="Buy">', 'Buy')
html('preformatted listing treated as prose', '<listing>A   B</listing>', 'A   B')
html('literal example markup vanishes', '<xmp>A<b>B</b></xmp>', 'A<b>B</b>')
html('plaintext consumes subsequent markup as tags', '<plaintext>A<b>B', 'A<b>B')
html('obsolete image alias loses text', '<image alt="Photo">', 'Photo')
html('stray closing paragraph merges prose', 'A</p>B', 'A\nB')


# RTF escapes, destinations and code pages
rtf('escaped tab character lost', 'A\\\tB', 'A\tB')
rtf('zero width line break lost', r'A\zwbo B', 'A\u200bB')
rtf('zero width nonbreak lost', r'A\zwnbo B', 'A\ufeffB')
rtf('RTF Unicode alternative replaced with lossy ANSI', r'{\upr{?}{\*\ud \u937?}}', 'Ω')
rtf('literal minus after a formatting switch swallowed', r'\b-negative', '-negative')
rtf('font charset ignored when switching to Cyrillic', r"{\fonttbl{\f0\fcharset204 Arial;}}\f0 \'c0", 'А')
rtf('font specific code page ignored', r"{\fonttbl{\f0\cpg1253 Arial;}}\f0 \'c1", 'Α')
rtf('default font not restored by plain', r"{\fonttbl{\f0\fcharset0 Arial;}{\f1\fcharset204 Arial;}}\f1 \'c0\plain \'c0", 'АÀ')
rtf('hidden web text displayed', r'A{\webhidden X}B', 'AB')
rtf('revision author list inserted into chapter', r'{\revtbl{Jo;}{Sam;}}Story', 'Story')
rtf('bookmark names printed alongside text', r'{\bkmkstart Sec}Story{\bkmkend Sec}', 'Story')
rtf('document variable value displayed', r'A{\docvar{Name}{Content}}B', 'AB')
rtf('footnote separator becomes first paragraph', r'{\ftnsep -----\par}Story', 'Story')
rtf('annotation initials visible', r'A{\atnid XY}B', 'AB')
rtf('private user properties exposed', r'{\userprops{\propname Label}{\staticval Value}}Story', 'Story')
rtf('linked template filename appears', r'{\template book.dot}Story', 'Story')
rtf('style names from latent styles appear', r'{\latentstyles{\lsdlockedexcept Normal;}}Story', 'Story')
rtf('font embedding description printed', r'A{\fontemb Font}B', 'AB')
rtf('shape property values shown as prose', r'A{\shpinst{\sp{\sn posh}{\sv 3}}}B', 'AB')
rtf('list prefix definition and rendered label both shown', r'{\pn{\pntxtb Section }}{\pntext Section 1. }Title', 'Section 1. Title')
rtf('repeated index target shown as prose', r'A{\rxe Page 1}B', 'AB')
rtf('form field setup mixed into result', r'A{\formfield{\ffname Name}{\ffdeftext Old}}B','AB')
rtf('drawing object data included in fallback', r'A{\objdata 0102}B','AB')
case('raw DBCS trail byte mistaken for backslash', 'text', 'rtf',
     br'{\rtf1\ansi\ansicpg932 '+ '表現'.encode('cp932')+b'}', '表現')
case('CRLF inside multibyte escape breaks character', 'text', 'rtf',
     br"{\rtf1\ansicpg932 \'82"+b'\r\n'+br"\'a0}", 'あ')


# Package metadata and resource selection
meta('metadata source line wrapping leaks into single-line title', '<title>North\n   Bound</title>', 'North Bound|||0')
meta('leading padding consumes title limit', '<title>'+' '*512+'Title</title>', 'Title|||0')
meta('duplicate author credits repeated', '<creator>Alex</creator><creator>Alex</creator>', '|Alex||0')
meta('illustrator credited as author', '<creator xmlns:opf="http://www.idpf.org/2007/opf" opf:role="ill">Artist</creator><creator>Author</creator>', '|Author||0')
meta('EPUB 3 primary title refinement ignored', '<title id="s">Subtitle</title><title id="m">Book</title><meta refines="#m" property="title-type">main</meta>', 'Book|||0')
meta('foreign title overrides published title', '<x:title xmlns:x="urn:custom">X</x:title><title>Book</title>', 'Book|||0')
meta('legacy Dublin Core container skipped', '<dc-metadata><title>Book</title></dc-metadata>', 'Book|||0')
meta('EPUB 3 author role refinement ignored', '<creator id="e">Editor</creator><creator>Writer</creator><meta refines="#e" property="role">edt</meta>', '|Writer||0')
epub('non-package XML accepted as book metadata','details','', '|||0',{'OPS/book.opf':'<root><metadata><title>Wrong</title></metadata></root>'})
case('unrelated XML treated as Word properties', 'details', 'docx', {'docProps/core.xml':'<root><title>Wrong</title></root>'}, '|||0')
case('Word page count with leading zeros dropped', 'details', 'docx', {'docProps/app.xml':'<Properties><Pages>0000007</Pages></Properties>'}, '|||7')
case('old Word core file used after broken relationship XML','details','docx',{'docProps/core.xml':'<properties><title>Wrong</title></properties>', '_rels/.rels':'<Relationships>'}, '|||0')
case('DOCX external thumbnail replaced by stale local copy','cover','docx',{'docProps/thumbnail.png':png,'_rels/.rels':'<Relationships><Relationship Type="http://schemas.openxmlformats.org/package/2006/relationships/metadata/thumbnail" TargetMode="External" Target="https://example.invalid/x.png"/></Relationships>'}, '')
case('broken JPEG prevents valid PNG thumbnail fallback','cover','docx',{'docProps/thumbnail.jpeg':b'broken','docProps/thumbnail.png':png},'146x220')
epub('container extension overrides real rootfile','epub',spine,'OPS/book.opf',chapter,roots=container('OPS/book.opf').replace('<rootfiles>', '<ext><rootfile full-path="missing"/></ext><rootfiles>'))
epub('container media type comparison case sensitive','epub',spine,'OPS/book.opf',chapter,roots=container('OPS/book.opf').replace('<rootfile ', '<rootfile media-type="Application/OEBPS-Package+XML" '))
epub('literal percent in package file name decoded as URL','epub',spine,'OPS/book%20name.opf',chapter,path='OPS/book%20name.opf')
epub('root-relative chapter fails to resolve','epub',spine.replace('a.xhtml','/OPS/a.xhtml'),'OPS/book.opf',chapter)
epub('empty chapter accepted as readable','epub',spine,'',{'OPS/a.xhtml':''})
epub('missing later chapter ignored','epub',spine.replace('</spine>', '<itemref idref="no"/></spine>'),'',chapter)
epub('ambiguous duplicate manifest IDs accepted','epub',spine.replace('<manifest>', '<manifest><item id="a" href="b.xhtml"/>'),'',{**chapter,'OPS/b.xhtml':'<html/>'})
epub('invalid zip path with dot component treated as canonical','epub',spine,'',{**chapter,'OPS/./a.xhtml':'<html/>'})
epub('wrong namespace attribute overwrites spine id','epub',spine.replace('idref="a"', 'idref="a" xmlns:x="urn:x" x:idref="bogus"'),'OPS/book.opf',chapter)
epub('guide outside guide section treated as cover','cover','<metadata><reference type="cover" href="pic.png"/></metadata>','',art)
epub('foreign manifest item used as cover','cover','<extension><item properties="cover-image" href="pic.png"/></extension>','',art)
epub('unrelated cover meta selects manifest image','cover','<extension><meta name="cover" content="c"/></extension><manifest><item id="c" href="pic.png"/></manifest>','',art)
epub('stray second guide entry masks valid cover','cover',guide.replace('</guide>', '<reference type="cover" href="bad.png"/></guide>').replace('page.xhtml','pic.png'),'146x220',art)
epub('broken cover image suppresses valid guide fallback','cover','<manifest><item properties="cover-image" href="bad.png"/></manifest>'+guide.replace('page.xhtml','pic.png'),'146x220',{**art,'OPS/bad.png':'bad'})
epub('XHTML object cover ignored','cover',guide,'146x220',{**art,'OPS/page.xhtml':'<html><object type="image/png" data="pic.png"/></html>'})
epub('SVG defs decoration selected over visible image','cover',guide,'146x220',{**art,'OPS/page.xhtml':'<svg><defs><image href="bad.png"/></defs><image href="pic.png"/></svg>','OPS/bad.png':'bad'})
epub('nested SVG cover wrapper not resolved','cover',guide,'146x220',{**art,'OPS/page.xhtml':'<html><img src="pic.svg"/></html>','OPS/pic.svg':'<svg><image href="pic.png"/></svg>'})
epub('XHTML base element ignored on cover page','cover',guide,'146x220',{'OPS/img/pic.png':png,'OPS/page.xhtml':'<html><head><base href="img/"/></head><img src="pic.png"/></html>'})
epub('cover ID padding prevents match','cover','<metadata><meta name="cover" content=" c "/></metadata><manifest><item id="c" href="pic.png"/></manifest>','146x220',art)
epub('extensionless image page with MIME case variant missed','cover','<manifest><item properties="cover-image" href="page" media-type="Application/XHTML+XML"/></manifest>','146x220',{**art,'OPS/page':'<html><img src="pic.png"/></html>'})


# Saved history, mail configuration and Word content
record = 'abc\treader@example.org\t2026-01-01T00:00:00Z\tBook.epub\taccepted\n'
case('BOM makes first history record invisible', 'history','tsv','\ufeff'+record,'yes')
case('recipient case breaks duplicate check on imported history','history','tsv',record.replace('reader','Reader'),'yes')
case('corrupt timestamp triggers duplicate','history','tsv',record.replace('2026-01-01T00:00:00Z','unknown'),'no')
case('impossible calendar date treated as sent','history','tsv',record.replace('01-01','02-30'),'no')
case('illegal filename escape treated as successful send','history','tsv',record.replace('Book','%xx'),'no')
case('binary filename data accepted in history','history','tsv',record.replace('Book','Bo\0ok'),'no')
case('trailing partial record ignored','history','tsv',record.rstrip(),'no')
mail('extension server takes priority over real provider','<extra>'+smtp('wrong.example.org')+'</extra>'+smtp(),server)
mail('empty duplicate field ignored',smtp().replace('<hostname>', '<hostname/><hostname>'),'')
mail('whitespace around server protocol drops setup',smtp().replace('"smtp"','" smtp "'),server)
mail('malformed nested username accepted beside real login',smtp().replace('<username>','<username><bad/></username><username>'),'')
mail('SMTP hostname with IPv6 literal ignored',smtp('2001:db8::1'),'2001:db8::1:465')
mail('zero-padded valid port skipped',smtp(port='000465'),server)
case('invalid OAuth server triggers sign-in warning','help','xml','<provider>'+smtp('bad..name',auth='OAuth2')+'</provider>','')
case('arbitrary XML root treated as mail config','mail','xml','<extension>'+smtp()+'</extension>','')
doc('deletion of paragraph mark still splits text','<w:p><w:pPr><w:rPr><w:del/></w:rPr></w:pPr><w:r>'+a+'</w:r></w:p>'+run(b),'AB')
doc('web-only hidden run exposed in text',run('<w:rPr><w:webHidden/></w:rPr>'+a)+run(b),'B')
doc('Word ruby pronunciation duplicated',run('<w:ruby><w:rt><w:r><w:t>kan</w:t></w:r></w:rt><w:rubyBase><w:r><w:t>漢</w:t></w:r></w:rubyBase></w:ruby>'),'漢')
doc('deleted table row kept','<w:tbl><w:tr><w:trPr><w:del/></w:trPr><w:tc>'+run(a)+'</w:tc></w:tr><w:tr><w:tc>'+run(b)+'</w:tc></w:tr></w:tbl>','B')
doc('column placeholder gridBefore ignored','<w:tbl><w:tr><w:trPr><w:gridBefore w:val="1"/></w:trPr><w:tc>'+run(a)+'</w:tc></w:tr></w:tbl>','\tA')
doc('merged cell shifts later columns','<w:tbl><w:tr><w:tc><w:tcPr><w:gridSpan w:val="2"/></w:tcPr>'+run(a)+'</w:tc><w:tc>'+run(b)+'</w:tc></w:tr></w:tbl>','A\t\tB')
doc('field code appears before its displayed result',run('<w:fldChar w:fldCharType="begin"/>'+a+'<w:fldChar w:fldCharType="separate"/>'+b+'<w:fldChar w:fldCharType="end"/>'),'B')
doc('duplicate body merges unrelated stories',run(a)+'</w:body><w:body>'+run(b),'')
doc('hidden run creates blank paragraph between visible paragraphs',run(a)+run('<w:rPr><w:vanish/></w:rPr>'+a)+run(b),'A\n\nB')


# Preserve unrelated branches while recovering malformed or omitted markup.
html('hidden nested list does not close an outer item', '<ul><li hidden>X<ul><li>X</ul><li>A</ul>', 'A')
html('raw script with entity names stays hidden', 'A<script>let x="&gt;"</script>B','AB')
html('legacy entity prefix not decoded in attributes', '<img alt="&copycat">','&copycat')
html('explicitly opened dialog stays readable','<dialog open>Story</dialog>', 'Story')
rtf('ignored destination inside Unicode alternative remains hidden',r'{\upr{?}{\*\ud Text{\*\foo Secret}}}','Text')
rtf('font changes confined to their run',r"{\fonttbl{\f0\fcharset0 Arial;}{\f1\fcharset204 Arial;}}{\f1 \'c0}\'c0",'АÀ')
doc('disabled webHidden does not suppress text',run('<w:rPr><w:webHidden w:val="off"/></w:rPr>'+a),'A')
doc('existing field result remains in place',run('<w:fldChar w:fldCharType="begin"/><w:instrText>PAGE</w:instrText><w:fldChar w:fldCharType="separate"/>'+a+'<w:fldChar w:fldCharType="end"/>')+run(b),'A\nB')
meta('two different authors retained', '<creator>Alex</creator><creator>Sam</creator>', '|Alex, Sam||0')
epub('XLink SVG references retained', 'cover',guide,'146x220',{**art,'OPS/page.xhtml':'<svg xmlns:xlink="http://www.w3.org/1999/xlink"><image xlink:href="pic.png"/></svg>'})
epub('cyclic image wrappers terminate','cover',guide,'',{'OPS/page.xhtml':'<html><img src="page.xhtml"/></html>'})
epub('external cover base never resolves locally','cover',guide,'',{**art,'OPS/page.xhtml':'<html><base href="https://example.invalid/"/><img src="pic.png"/></html>'})
epub('external chapter host never resolves locally','epub',spine.replace('a.xhtml','//example.org/a.xhtml'),'',{'example.org/a.xhtml':'<html/>'})
case('history percent and tab escapes retained','history','tsv',record.replace('Book','100%25%09Book'),'yes')
mail('real fallback after invalid nested scalar',smtp('wrong.example.org').replace('<port>','<port/><port>')+smtp(),server)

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
