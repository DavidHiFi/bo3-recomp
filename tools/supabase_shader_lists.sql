-- BO3 Recomp - shared pipeline lists (community shader preload). Run it once in the project's SQL Editor.
--
-- What is shared: for each map, the pipelines the game asked for - the hashes of its two shaders and the render state (blend,
-- formats, topology) as a small base64 record. NO shader code and nothing of the game's files: a hash tells which shader, not what it is.
-- Every device uploads the pipelines it saw that the list did not have; every device downloads the list of the map it is loading and
-- builds the variants of a shader as soon as one of them is needed (fewer hitches). Nobody can read the table directly.

create table if not exists public.shader_pipelines (
    game      text        not null check (game in ('zm', 'mp')),
    map       text        not null check (map ~ '^[a-z0-9_]{1,40}$'),
    device    text        not null check (device ~ '^[a-z0-9._-]{1,100}$'),   -- GPU + driver + phone model of the device that saw it
    desc_size integer     not null check (desc_size between 64 and 1024),
    rec       text        not null check (length(rec) <= 1400),
    seen      integer     not null default 1,
    updated   timestamptz not null default now(),
    primary key (game, map, device, desc_size, rec)
);
alter table public.shader_pipelines enable row level security;   -- (no policies: only the functions below touch it)

create or replace function public.shader_lists_upload(p_game text, p_map text, p_device text, p_desc_size integer, p_recs jsonb)
returns integer
language plpgsql
security definer
set search_path = public
as $$
declare n integer := 0; r text;
begin
    if p_game not in ('zm', 'mp') or p_map !~ '^[a-z0-9_]{1,40}$' or p_device !~ '^[a-z0-9._-]{1,100}$' or p_desc_size not between 64 and 1024
       or jsonb_typeof(p_recs) <> 'array' or jsonb_array_length(p_recs) > 400 then
        return 0;
    end if;
    for r in select jsonb_array_elements_text(p_recs) loop
        continue when length(r) <> 4 * ceil(p_desc_size / 3.0) or r !~ '^[A-Za-z0-9+/=]+$';
        insert into public.shader_pipelines (game, map, device, desc_size, rec) values (p_game, p_map, p_device, p_desc_size, r)
        on conflict (game, map, device, desc_size, rec) do update set seen = public.shader_pipelines.seen + 1, updated = now();
        n := n + 1;
    end loop;
    return n;
end;
$$;

-- the list of one map for one exact device (GPU + driver + model); when nobody with that device has sent it yet, what other devices saw
-- (the records do not depend on the device: it only makes the list exact). The most seen first.
create or replace function public.shader_list_get(p_game text, p_map text, p_device text, p_desc_size integer)
returns jsonb
language plpgsql
stable
security definer
set search_path = public
as $$
declare res jsonb;
begin
    select coalesce(jsonb_agg(rec), '[]'::jsonb) into res from (
        select rec from public.shader_pipelines
        where game = p_game and desc_size = p_desc_size and map = p_map and device = p_device
        order by seen desc, updated desc limit 4000) t;
    if jsonb_array_length(res) = 0 then
        select coalesce(jsonb_agg(rec), '[]'::jsonb) into res from (
            select rec from public.shader_pipelines
            where game = p_game and desc_size = p_desc_size and map = p_map
            group by rec order by sum(seen) desc limit 4000) t;
    end if;
    return res;
end;
$$;

grant execute on function public.shader_lists_upload(text, text, text, integer, jsonb) to anon, authenticated;
grant execute on function public.shader_list_get(text, text, text, integer) to anon, authenticated;
