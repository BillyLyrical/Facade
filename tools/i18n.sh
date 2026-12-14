#!/bin/sh
# i18n.sh — polyglot wrapper for i18n management
#   i18n.sh index              generate 00INDEX from [about] sections
#   i18n.sh zip [out]          create .i18nz archive (default: i18n/facade-i18n.i18nz)
#   i18n.sh list               list available translations from 00INDEX
#   i18n.sh import [file|dir]  import .i18n files into database
#   i18n.sh import-all         import all bundled translations
#   i18n.sh export <lang> [out] export language from DB to .i18n

REPO="${REPO:-$(cd "$(dirname "$0")/.." && pwd)}"
POLYGLOT="$REPO/facade/src/polyglot/polyglot"

if [ ! -f "$POLYGLOT" ]; then
	echo "polyglot not built — run: make -C facade/src/polyglot"
	exit 1
fi

# Always operate on the repo's bundled pack, not $FACADE_HOME/i18n.
# polyglot takes <command> [options] — command must be first non-flag arg.
I18N_DIR="$REPO/i18n"

case "$1" in
	index)
		"$POLYGLOT" index --i18n-dir "$I18N_DIR"
		;;
	zip)
		"$POLYGLOT" zip --i18n-dir "$I18N_DIR" ${2:+--out "$2"}
		;;
	list)
		"$POLYGLOT" list --i18n-dir "$I18N_DIR"
		;;
	import)
		if [ -n "$2" ]; then
			if [ -d "$2" ]; then
				"$POLYGLOT" import --i18n-dir "$I18N_DIR" --dir "$2"
			elif [ -f "$2" ]; then
				"$POLYGLOT" import --i18n-dir "$I18N_DIR" --file "$2"
			else
				echo "not found: $2"
				exit 1
			fi
		else
			"$POLYGLOT" import --i18n-dir "$I18N_DIR"
		fi
		;;
	import-all)
		"$POLYGLOT" import --i18n-dir "$I18N_DIR" --dir "$I18N_DIR"
		;;
	export)
		if [ -z "$2" ]; then
			echo "usage: i18n.sh export <lang> [outfile]"
			exit 1
		fi
		"$POLYGLOT" export --i18n-dir "$I18N_DIR" --lang "$2" ${3:+--out "$3"}
		;;
	*)
		echo "usage: i18n.sh [index|zip|list|import|import-all|export] [arg]"
		echo ""
		echo "commands:"
		echo "  index       generate 00INDEX from [about] sections in .i18n files"
		echo "  zip [out]   create .i18nz archive for distribution"
		echo "  list        show available translations with titles"
		echo "  import [f]  import a .i18n file or directory into the database"
		echo "  import-all  import all bundled translations"
		echo "  export <l>  export language from DB to .i18n (optional outfile)"
		;;
esac
