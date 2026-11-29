# Reply templates

Starting points, not form letters. Fill in specifics, cut what doesn't apply, and keep
replies short and friendly. Write as the maintainer: first person, no signature, no
@mentions, no mention of automated triage. Thank first-time reporters.

## Needs info

> Thanks for the report. To track this down I need a bit more:
>
> - WWIV version or build number
> - Platform: Windows, Linux (which distro), or OS/2
> - Steps to reproduce, and what you expected instead
> - Any relevant lines from the BBS or network logs
>
> {Specific question about this report, if any.}

## Still happening? (stale)

> This one has been open a while, and a lot has changed since. Could you check whether it
> still happens on a current build? If it does, the version and steps would help. If I
> don't hear back I'll close it, but it can always be reopened.

## Already fixed

> This should be fixed by {commit or PR link}, which is in builds from {build or date} on.
> Closing, but please reopen if you still see it on a current build.

## Duplicate

> This looks like the same problem as #{M}, so I'm closing this in favor of that one.
> {If this report adds something: "Your details about X are useful, so I've noted them
> there."} Please follow #{M} for updates.

## Won't fix

> Thanks for the suggestion. I'm not planning to do this, because {honest, specific
> reason: unsupported platform, conflicts with X, better handled by Y}. Closing, but
> happy to revisit if things change.

## Not reproducible

> I wasn't able to reproduce this on {platform and build} following the steps above.
> {What was tried.} If you can still make it happen, the exact steps and logs would let me
> take another look.

## Confirmed

> Thanks, I can see what's happening here: {one-sentence cause, if known}. {Optional:
> "This would make a good first contribution if anyone wants to pick it up; the relevant
> code is in `path/file.cpp`."}
