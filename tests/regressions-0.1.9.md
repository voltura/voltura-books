# Voltura Books 0.1.9 regression cases

The first 100 cases in [the fixture suite](regressions.py) failed with the production code at b6e3d75. The numbers identify observed failures on generated files. Some share a parser fix. The remaining cases check behavior to preserve.

## HTML text

1. Comparison swallows following prose
2. Script comparison hides rest of chapter
3. Implicit head end loses body
4. Standalone document title leaks into text
5. Nested template exposes inner markup
6. Hidden attribute ignored
7. Preformatted indentation collapsed
8. Extra blank lines between paragraphs
9. Adjacent table cells merged
10. Lower level heading merged with paragraph text
11. Definition term joined to definition
12. Quotation boundary lost
13. Thematic break merges words
14. Image text alternative missing
15. Custom element name clipped at hyphen
16. Unescaped ampersand consumes adjacent reference
17. Typographic named references shown as code
18. Numeric reference missing optional semicolon
19. Nonbreaking space collapsed
20. Invalid Unicode scalar silently disappears
21. Malformed numeric reference loses literal text
22. Legacy numeric punctuation maps to control
23. Textarea markup interpreted as tags
24. Unquoted attribute apostrophe swallows body
25. Source indentation left at line end
26. Collapsed details expose hidden answer
27. Legacy ampersand reference before space
28. Ruby fallback parentheses duplicate pronunciation

## RTF text

29. Smart quotes disappear
30. Apostrophes disappear in contractions
31. Nonbreaking hyphen dropped
32. Discretionary hyphen dropped
33. Nonbreaking space becomes breakable
34. Fixed width spacing commands ignored
35. Bidirectional marks dropped
36. Joiners lost in complex scripts
37. Page boundary merges words
38. Section boundary merges words
39. Nested table loses structure
40. Escaped newline dropped
41. Hidden character runs visible
42. Plain formatting fails to reset visibility
43. Revision deletions included
44. First page header leaks into body
45. Facing page footer leaks into body
46. Comment metadata leaks into prose
47. File table paths mistaken for text
48. Index entry duplicated in prose
49. Unicode fallback skips next group
50. Fallback control word replaces following letter
51. Binary fallback consumes real text
52. Shift-JIS hex pair decoded byte by byte
53. UTF-8 multi-byte literals corrupted
54. Code page change escapes group
55. Mac Roman interpreted as Windows Western
56. Unpaired surrogate makes entire text unreadable
57. Out-of-range Unicode wraps into ASCII
58. Data after root leaks into text

## Word text

59. Carriage return omitted
60. Word hard hyphen omitted
61. Word soft hyphen omitted
62. Absolute tab omitted
63. Tab stop definitions appear as content
64. Moved text shown twice
65. Hidden run displayed
66. Alternate layout duplicates text
67. Equation content missing
68. Table columns split across lines
69. Empty paragraph lost
70. Nondefault main part ignored
71. Nested fake document treated as main part

## Book details

72. Subtitle replaces primary title
73. Empty title captures unrelated metadata
74. Metadata padding breaks display
75. Inline markup truncates metadata
76. Nonmetadata title overrides book title
77. Metadata truncates surrogate pair
78. Partial XML applied as complete metadata
79. Page count accepts trailing junk
80. Extended properties override core fields
81. Custom core properties location missed

## Cover previews

82. Guide points directly at picture
83. EPUB 2 cover id references wrapper page
84. Guide stops at missing decoration
85. Broken guide XML used as a valid cover
86. Whitespace around cover URL breaks lookup
87. SVG cover wrapper not followed
88. Custom Word thumbnail location missed

## EPUB loading

89. Directory ending in two dots falsely rejected
90. Item reference outside spine accepted
91. Unresolved spine item accepted
92. Non-OPF root selected before book

## Mail setup

93. Invalid server hides working alternative
94. Split authentication text ignored
95. XML field padding prevents setup
96. Duplicate ports combined into different port
97. Nested provider extension treated as settings
98. OAuth-only alternative overwrites password instructions

## Sent history

99. CRLF history loses duplicate warning
100. Damaged history record triggers false duplicate
