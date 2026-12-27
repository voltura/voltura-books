# Voltura Books 0.1.11 regression checks

The [local fixture suite](regressions.py) reproduced 114 failures with the 0.1.10 probe at commit 7ff6218. The list groups related cases into 100 observable defects. Several fixes share parser code. Numbers in the right column are the fixture IDs printed by the test runner.

To compare two builds, run the same suite against each compiled probe with **python tests/regressions.py path/to/regression_probe.exe**. The tests use temporary files and do not send mail. The 0.1.10 probe passed 132 of 246 cases. The 0.1.11 probe passed all 246.

## HTML text

| # | Failure in 0.1.10 | Cases |
| ---: | --- | --- |
| 1 | Omitted head end hides bare body text | 118 |
| 2 | Hidden paragraph hides a following section | 119 |
| 3 | Omitted definition end inherits hidden term | 120 |
| 4 | Omitted cell end loses tab under inline formatting | 122 |
| 5 | Option labels run together | 123 |
| 6 | Closed dialog leaks into body | 124 |
| 7 | Fallback video markup leaks into prose | 125 |
| 8 | Hidden paragraph with implied list close hides next item | 126 |
| 9 | Hidden colgroup hides table data | 127 |
| 10 | New table section inherits visibility from omitted tbody end | 128 |
| 11 | Fieldset and legend run into contents | 129 |
| 12 | Block before explicit break loses empty line | 130 |
| 13 | Caption merges with first cell | 131 |
| 14 | Duplicate alt attribute displays both values | 132 |
| 15 | Entity followed by text misses longest legacy prefix | 133 |
| 16 | Legacy Latin-1 reference without semicolon lost | 134 |
| 17 | HTML5 named characters fail for punctuation, combining sequences and supplementary characters | 135, 136, 137 |
| 18 | Attribute equals sign misinterpreted as entity delimiter | 138 |
| 19 | Comment alternate close swallows chapter | 139 |
| 20 | Unterminated image tag displays partial alternative | 140 |
| 21 | Bogus closing break loses line boundary | 141 |
| 22 | Second summary exposes collapsed details content | 142 |
| 23 | Image submit button loses its label | 143 |
| 24 | Preformatted listing treated as prose | 144 |
| 25 | Literal example markup vanishes | 145 |
| 26 | Plaintext consumes subsequent markup as tags | 146 |
| 27 | Obsolete image alias loses text | 147 |
| 28 | Stray closing paragraph merges prose | 148 |

## RTF text

| # | Failure in 0.1.10 | Cases |
| ---: | --- | --- |
| 29 | Escaped tab character lost | 149 |
| 30 | Zero-width break and nonbreak controls disappear | 150, 151 |
| 31 | RTF Unicode alternative replaced with lossy ANSI | 152, 236 |
| 32 | Literal minus after a formatting switch swallowed | 153 |
| 33 | Font-specific character sets and code pages are ignored | 154, 155, 237 |
| 34 | Default font not restored by plain | 156 |
| 35 | Hidden web text displayed | 157 |
| 36 | Revision and annotation author metadata appears in the chapter | 158, 162 |
| 37 | Bookmark names printed alongside text | 159 |
| 38 | Document variable value displayed | 160 |
| 39 | Footnote separator becomes first paragraph | 161 |
| 40 | Private user properties exposed | 163 |
| 41 | Linked template filename appears | 164 |
| 42 | Style names from latent styles appear | 165 |
| 43 | Embedded font or drawing object data appears as prose | 166, 171 |
| 44 | Shape property values shown as prose | 167 |
| 45 | List prefix definition and rendered label both shown | 168 |
| 46 | Repeated index target shown as prose | 169 |
| 47 | Form field setup mixed into result | 170 |
| 48 | Raw DBCS trail byte mistaken for backslash | 172 |

## Book details

| # | Failure in 0.1.10 | Cases |
| ---: | --- | --- |
| 49 | Metadata source line wrapping leaks into single-line title | 174 |
| 50 | Leading padding consumes title limit | 175 |
| 51 | Duplicate author credits repeated | 176 |
| 52 | Illustrator credited as author | 177 |
| 53 | EPUB 3 primary title refinement ignored | 178 |
| 54 | Foreign title overrides published title | 179 |
| 55 | Legacy Dublin Core container skipped | 180 |
| 56 | EPUB 3 author role refinement ignored | 181 |
| 57 | Non-package XML accepted as book metadata | 182 |
| 58 | Unrelated XML treated as Word properties | 183 |
| 59 | Word page count with leading zeros dropped | 184 |
| 60 | Old Word core file used after broken relationship XML | 185 |

## Word thumbnails

| # | Failure in 0.1.10 | Cases |
| ---: | --- | --- |
| 61 | DOCX external thumbnail replaced by stale local copy | 186 |
| 62 | Broken JPEG prevents valid PNG thumbnail fallback | 187 |

## EPUB loading

| # | Failure in 0.1.10 | Cases |
| ---: | --- | --- |
| 63 | Container extension overrides real rootfile | 188 |
| 64 | Container media type comparison case sensitive | 189 |
| 65 | Literal percent in package file name decoded as URL | 190 |
| 66 | Root-relative chapter fails to resolve | 191 |
| 67 | Empty chapter accepted as readable | 192 |
| 68 | Missing later chapter ignored | 193 |
| 69 | Ambiguous duplicate manifest IDs accepted | 194 |
| 70 | Invalid zip path with dot component treated as canonical | 195 |
| 71 | Wrong namespace attribute overwrites spine id | 196 |

## EPUB covers

| # | Failure in 0.1.10 | Cases |
| ---: | --- | --- |
| 72 | Cover hints outside the guide, manifest or metadata override the real cover | 197, 198, 199 |
| 73 | Stray second guide entry masks valid cover | 200 |
| 74 | Broken cover image suppresses valid guide fallback | 201 |
| 75 | XHTML object cover ignored | 202 |
| 76 | SVG defs decoration selected over visible image | 203 |
| 77 | Nested SVG cover wrapper not resolved | 204 |
| 78 | XHTML base element ignored on cover page | 205, 243 |
| 79 | Cover ID padding prevents match | 206 |
| 80 | Extensionless image page with MIME case variant missed | 207 |

## Sent history

| # | Failure in 0.1.10 | Cases |
| ---: | --- | --- |
| 81 | BOM makes first history record invisible | 208 |
| 82 | Recipient case breaks duplicate check on imported history | 209 |
| 83 | Invalid timestamps and impossible dates cause false duplicate warnings | 210, 211 |
| 84 | Illegal filename escape treated as successful send | 212 |
| 85 | Binary filename data accepted in history | 213 |

## Mail setup

| # | Failure in 0.1.10 | Cases |
| ---: | --- | --- |
| 86 | Extension server takes priority over real provider | 215 |
| 87 | Empty or nested settings mask duplicate mail fields | 216, 218, 246 |
| 88 | Whitespace around server protocol drops setup | 217 |
| 89 | SMTP hostname with IPv6 literal ignored | 219 |
| 90 | Zero-padded valid port skipped | 220 |
| 91 | Invalid OAuth server triggers sign-in warning | 221 |
| 92 | Arbitrary XML root treated as mail config | 222 |

## Word text

| # | Failure in 0.1.10 | Cases |
| ---: | --- | --- |
| 93 | Deletion of paragraph mark still splits text | 223 |
| 94 | Web-only hidden run exposed in text | 224 |
| 95 | Word ruby pronunciation duplicated | 225 |
| 96 | Deleted table row kept | 226 |
| 97 | Column placeholder gridBefore ignored | 227 |
| 98 | Merged cell shifts later columns | 228 |
| 99 | Field code appears before its displayed result | 229 |
| 100 | Duplicate body merges unrelated stories | 230 |
