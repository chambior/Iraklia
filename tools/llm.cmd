@echo off
rem Jouer a Iraklia en ligne de commande (joueur LLM) : voir docs/llm-joueur.md.
"%~dp0..\server\.venv\Scripts\python.exe" "%~dp0iraklia_llm.py" %*
