-- BO3 Recomp - launcher: server activity numbers (players online, open games). Run it once in the
-- project's SQL Editor. Only counts leave the database (no names, addresses or accounts), so the
-- launcher can read them before the player signs in.

create or replace function public.launcher_stats()
returns json
language sql
security definer
set search_path = public
as $$
    select json_build_object(
        'players', (select count(distinct owner) from public.online_peers where updated_at > now() - interval '40 seconds'),
        'games',   (select count(*)              from public.online_peers where updated_at > now() - interval '40 seconds')
    );
$$;

revoke all on function public.launcher_stats() from public;
grant execute on function public.launcher_stats() to anon, authenticated;
