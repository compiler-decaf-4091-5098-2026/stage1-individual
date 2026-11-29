# project-template
Project template for developing a tutorial compiler in the Decaf language.

## Build and run

Use JDK 17 or later and a POSIX shell (Git Bash on Windows). Put `java` and
`javac` on `PATH` or set `JAVA_HOME`. Run these commands from the repository root.

```sh
./build.sh
./run.sh -t scan Examples/expressions.decaf
./run.sh -t parse Examples/hello.decaf
```

The `scan` target prints tokens with line and column numbers. The `parse`
target prints the syntax tree. The hello example demonstrates parsing an import
and a call with a string argument.

| Command | Expected result |
| --- | --- |
| `./run.sh -t scan Examples/scan_ok.decaf` | Tokens for a valid input with comments and literals |
| `./run.sh -t scan Examples/scan_all.decaf` | An example of every token kind |
| `./run.sh -t scan Examples/scan_error.decaf` | Lexical error at `@`, line 2, column 5 |
| `./run.sh -t parse Examples/parse_ok.decaf` | Syntax tree for two methods and a method call |
| `./run.sh -t parse Examples/parse_error.decaf` | Missing semicolon reported at `}`, line 4, column 1 |

Try `./run.sh -t scan Examples/parse_error.decaf` as well. It prints tokens
successfully because the missing semicolon is detected during parsing.

## Tests

```sh
sh Tests/run-tests.sh
```

The test runner builds the project and checks the scanner, parser, and error
diagnostics through `run.sh`.
