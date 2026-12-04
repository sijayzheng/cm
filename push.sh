#!/bin/bash

git add .
git commit -m "update"
git push origin main
git tag v$(date +%Y%m%d%H%M%S)
git push origin --tags