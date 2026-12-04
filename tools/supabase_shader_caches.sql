-- BO3 Recomp - curated pipeline caches (the "safe mode" of sharing compiled shaders). Run it once in the project's SQL Editor.
--
--   shader-caches : PUBLIC read, nobody can write with the app's key (only the owner, with the service key: tools/shader_cache_admin.py).
--                   One file per exact device: <gpu>_<driver>_<model>.bin = the driver's VkPipelineCache. The game merges it into its own
--                   cache (the driver refuses a blob of another GPU / driver version).
--   shader-intake : devices that agreed to share send their cache here (insert only: nobody can list or read it with the app's key).
--                   The owner reviews it and publishes what he trusts. A stranger's file never reaches a driver without that step.

insert into storage.buckets (id, name, public, file_size_limit)
values ('shader-caches', 'shader-caches', true, 104857600)
on conflict (id) do update set public = true, file_size_limit = 104857600;

insert into storage.buckets (id, name, public, file_size_limit)
values ('shader-intake', 'shader-intake', false, 104857600)
on conflict (id) do update set public = false, file_size_limit = 104857600;

drop policy if exists "shader intake: insert only" on storage.objects;
create policy "shader intake: insert only" on storage.objects
    for insert to anon, authenticated
    with check (bucket_id = 'shader-intake' and name ~ '^[a-z0-9._-]{1,100}/[0-9]{1,12}\.bin$');
