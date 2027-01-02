Dream code Code-Style definitions
---------------------------------

# GENERAL CONVENTIONS

- tab size: 4 (taps are NOT replaced by spaces)
- maximum line width: 80 characters



# USAGE OF BRACKETS

- ```if```, ```while```, ```do``` commands:

```c++
[command1]
{
	/* Code 1 */

	[command2]
	{
		/* Code 2 (more than one line) */
	}
}
```

- exception: if only one line of code, do not use brackets:

```c++
[command1]
	/* Code (only one line) */
```

- switch command:

```c++
switch ([variable])
{
case [condition1]:
	/* Code for condition 1 */
	break;

case [condition2]:
	/* Code for condition 2 */
	break;
}
```


# COMMENTS

- Comments start with capital letters
- regular comments shall be placed in front of the command:

```c++
/* This is the comment for the next line */
[command]
```
- short comments can be placed right after the command:
```c++
[command] /* Short comment (1 space between command and comment) */
```
- long comments (e.g. a function description):
```c++
/*
	This is a long description for the following section of code. The text is
	written with increased indent whereby the indent is realized with tabs.
*/
```
- sections comments (there are always two empty lines before a section):
```c++
/******************************************************************************\
* This is a section                                                            *
\******************************************************************************/

/* This is a subsection *******************************************************/

/* This is a subsubsection -------------------------------------------------- */
```


# PREPROCESSOR DIRECTIVES

- insert spaces if preprocessor directives are in if condition:
```c+++
#ifdef HAVE_CONFIG_H
# include "config.h" /* Here, a space is included between # and the command */
#endif
```


# TOOLS

These files apply the rules above. Most editors find them by themselves.

| File | Used by |
|------|---------|
| `.clang-format`, `.clang-format-ignore` | clang-format 14 or later (the ignore file: 18 or later) |
| `.clang-tidy` | clang-tidy |
| `.editorconfig` | most editors |
| `.kateconfig` | KDevelop, Kate |
| `format_sources` | KDevelop |

- Format only the lines you change. Many older files are indented with spaces;
  reformatting a whole file hides the real change and causes merge conflicts.

```sh
git add -u
git clang-format        # formats the staged lines
git diff                # check the result, then "git add -u" again
```

- clang-format cannot check everything: brackets around a single line, capital
  letters in comments and the two empty lines before a section are up to you.
- clang-tidy needs to know how the files are compiled:

```sh
cmake -S . -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build
clang-tidy -p build src/Parameter.cpp
```

## KDevelop

Once, in Settings > Configure KDevelop > Source Formatter: for C++ and C, choose
the formatter "Custom Script Formatter" and the style
"KDevelop: kdev_format_source".

Then select the lines you changed and use "Reformat Source", or "Reformat Line"
for one line. Without a selection the whole file is reformatted.
