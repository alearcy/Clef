# D132 — Assistant: sign in with ChatGPT

Status: DRAFT, awaiting approval. Builds on [D89](D89-AI-Assistant-MCP.md) (in-app chat, providers, Keychain) and
[D17](D17-Commands-And-Keybindings.md) (commands).

## Interview (2026-12-17)

- The composer wants to use the ChatGPT plan already paid for, without an OpenAI API key.
- Anthropic stays on its API key only: a Claude subscription is not offered to third-party hosts.
- Default model: the one chosen in Settings; when none is chosen, the newest model the account offers (today
  "SOL 6.3 Astra") at medium reasoning effort. The effort is a setting the composer can change.

## Behaviour

1. Settings › Assistant, provider OpenAI, gains an **Access** choice: *API key* (D89, unchanged) or *ChatGPT account*.
2. *ChatGPT account* shows **Sign in with ChatGPT…**. It opens the system browser on OpenAI's official
   "Sign in with ChatGPT" page (OAuth with PKCE, loopback redirect to Clef); Clef never sees the password.
   While waiting, the row says "Waiting for the browser…" with **Cancel**.
3. Signed in, the row shows the account e-mail and plan and **Sign out**. Tokens live in the Keychain (as D89's
   key), refresh silently, and are never written to the project or settings files.
4. **Model**: a menu of the models the account offers, plus *Newest (automatic)*, the default. **Reasoning effort**:
   Low, Medium (default), High. Both are per-user settings, shown in the chat panel's Model menu too.
5. Requests go to OpenAI's Responses API with the account token; the tool layer is the same as D89.
6. Errors: expired or revoked sign-in → "Sign in again" on the failed row, with **Retry** after it; plan limit
   reached → the provider's message and when the limit resets, if given. Nothing is retried in the background.
7. Commands (registry, Commands search, assignable keystroke): "Sign in with ChatGPT", "Sign out of ChatGPT",
   "Assistant reasoning effort: Low/Medium/High".

## Acceptance

- Sign in, chat with a tool call, quit and reopen: still signed in, no browser.
- Sign out removes the tokens from the Keychain; the API-key path still works unchanged.
- *Newest (automatic)* picks the newest model listed for the account; a chosen model and effort are sent as chosen.
- No token in project, settings or logs (grep of the package and the preferences file).

## Open points

- OpenAI lists third-party use of "Sign in with ChatGPT" as a programme for selected partners. Clef may need to
  register (client id, open-source terms; Clef is AGPL-3.0) before it works outside development. To verify first.
- Exact endpoints, scopes and the models list call: from OpenAI's developer documentation at implementation time.
