# Guidance for AI agents

For AI coding agents, and anyone using one, contributing to `itp-packet`. See [README.md](README.md) for what the library does and how to run the tests and formatter.

The aim is a diff the maintainer can read once and understand: it does what was asked, in words the codebase already uses, and touches nothing else.

## What a `SetResponse` means

As far as we know, the heat pump cannot reject a request. It either sends the expected response or sends nothing.

- A `SetResponse` means only that the `SetRequest` was received. One with an invalid value still gets a `SetResponse`, but the value isn't changed, and the next `GetRequest` returns the old (or default) value.
- No response doesn't indicate anything in particular. Log that the expected packet wasn't received, and don't guess at a reason. (Some heat pumps may not support a particular packet, or there may have been a communication error)
- To find out whether a change took effect, send a `GetRequest`. Don't add handling or log messages for "rejected" or "failed" requests.

## Use the codebase's words

Name things after the packet types and classes they refer to, in code, comments, logs, test names, commit messages and PR descriptions.

| Use | Not |
|---|---|
| `SetResponse` | acknowledge, ACK |
| `GetRequest`, or "update" for the heat pump's own `do_update_queries()` | poll |
| `SetRequest` | write (here that means UART output, as in `write_raw_packet_()`) |
| thermostat | wall, wall controller |
| heat pump | indoor unit, head |

Before introducing a term, check that it is already in use:

```sh
git grep -iw "<term>" -- src README.md
```

If there are no matches, find the existing word for it. When this was written, "acknowledge" and "poll" had none, while `SetResponse` and `GetRequest` were used throughout.

## Change only what the task needs

Before committing, go through the diff hunk by hunk and ask: **if I revert this hunk, does the change still work?** If it does, revert it.

This hunk came from a commit that skips a response when the thermostat is already transmitting. The skip was added in a different function, so none of this was needed:

```diff
 void Thermostat::loop() {
-  if (in_flight_request_.is_running()) {
-    // If there is already a request being processed, don't do anything else and just wait for it to return.
-    // TODO: This is where we should check to see if the thermostat has sent another packet and cancel the inflight one
-  } else {
-    if (std::optional<RawPacket> rp = check_for_packet()) {
-      in_flight_request_ = handle_thermostat_request(rp.value());
-    }
+  if (in_flight_request_.is_running())
+    return;
+
+  if (std::optional<RawPacket> rp = check_for_packet()) {
+    in_flight_request_ = handle_thermostat_request(rp.value());
   }
 }
```

It behaves the same, but the reviewer has to work that out, and an explanation and a TODO were lost along the way.

- Don't restructure control flow, rename, reorder or reword code you happen to be near.
- Keep existing comments and TODOs unless your change makes them wrong. If it does, say so in the commit message.
- In new code, prefer `if`/`else` to an early `return`. Don't convert existing code in either direction.
- If you notice something else worth fixing, mention it in the PR instead of fixing it.

## Make the commit message cover the whole commit

One commit may contain several changes, but its message must mention all of them. Before committing, match each hunk of `git diff --staged` to the words that describe it. If a hunk has none, add them or take the hunk out.

Always mention:

- changes to what is sent to the heat pump or the thermostat, including for unknown packets
- added, removed or reworded log messages
- removed TODOs, comments or tests

For example, "Reply to thermostat from cache" is not enough for a commit that also starts responding to unknown `SetRequest`s before the heat pump does.

## Say when an AI agent helped

End the message of any commit an AI agent helped write with an `Assisted-by:` line naming the agent:

```
Assisted-by: Claude
```

Don't add a `Co-Authored-By:` line for an agent, even if your tool does so by default. The person making the commit is its author and is responsible for it.

## Prefer the simple version

- Implement what was asked, then stop. Propose further safeguards in the PR, with the log or test that shows they are needed.
- Before adding state to guard against a problem, check whether moving existing code avoids it. For example, invalidating the cache when a `SetRequest` is sent, rather than when it is queued, needs no counter of queued requests.
- Some repetition is fine. `Thermostat::handle_thermostat_request` spells out each command so that each can change independently; don't fold the cases into a helper that has to work out which kind of packet it was given.
- List the commands you handle in a `switch`. Don't let `default:` apply behavior to commands you haven't considered.
