-- BO3 Recomp - monthly rankings of the launcher (Online section). Run it once in the project's SQL Editor,
-- after supabase_accounts.sql.
--
-- match_results: one row per finished ONLINE match, written by the game (the signed-in player's own rows only).
--   mode 'mp': value = kills of the match;  mode 'zm': value = the round reached.
-- Nobody can read the table directly: leaderboard_top() returns only the top 10 names + numbers of the last 30 days
-- (multiplayer: the sum of kills; zombies: the highest round).

create table if not exists public.match_results (
    id        bigint generated always as identity primary key,
    owner     uuid        not null default auth.uid() references auth.users (id) on delete cascade,
    username  text        not null,
    mode      text        not null check (mode in ('mp', 'zm')),
    value     integer     not null check (value >= 0 and value < 100000),
    map       text,
    played_at timestamptz not null default now()
);
create index if not exists match_results_mode_time on public.match_results (mode, played_at desc);

alter table public.match_results enable row level security;
drop policy if exists "insert own results" on public.match_results;
create policy "insert own results" on public.match_results for insert with check (owner = auth.uid());

create or replace function public.leaderboard_top(p_mode text)
returns json
language sql
stable
security definer
set search_path = public
as $$
    select coalesce(json_agg(t order by t.value desc), '[]'::json)
    from (
        select username,
               case when p_mode = 'mp' then sum(value) else max(value) end as value
        from public.match_results
        where mode = p_mode and played_at > now() - interval '30 days'
        group by username
        order by 2 desc
        limit 10
    ) t;
$$;

revoke all on function public.leaderboard_top(text) from public;
grant execute on function public.leaderboard_top(text) to anon, authenticated;
