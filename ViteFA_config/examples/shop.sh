#!/bin/sh
# Reads settings of this machine in a shell script. Usage: shop.sh [ENVIRONMENT]
environment=${1:-shop}

if title=$(vitefa read --env "$environment" title); then
  echo "title: $title"
elif [ $? -eq 3 ]; then
  echo "title: (no title)"
else
  exit 1
fi

# A list or map can be given to any program that understands JSON.
vitefa read --env "$environment" ports | tr -d '[] ' | tr ',' '\n' | while read -r port; do
  echo "port: $port"
done
