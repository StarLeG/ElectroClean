# Задача: настроить безопасность GitHub Actions и репозитория по практикам open-source

Репозиторий: `StarLeG/<REPO>` (публичный). Замени `<REPO>` на имя репозитория из `git remote get-url origin`.
Инструменты: `gh` CLI (авторизован с правами на администрирование репозитория) и `git`.

## Правила работы

1. Сначала проверь доступ: `gh auth status` и `gh api repos/StarLeG/<REPO> --jq '.permissions'`. Если нет `admin: true`, остановись и сообщи.
2. Перед любым изменением выведи текущие настройки (GET-запросы) и краткий план изменений.
3. Меняй только то, что описано ниже. Секреты и переменные репозитория не трогай. Ничего не удаляй.
4. Не делай force push и не пушь в `main` напрямую: все изменения файлов идут через ветку `chore/security-hardening` и Pull Request.
5. После всех шагов повторно прочитай настройки и покажи итоговую таблицу «параметр → было → стало».

## Шаг 1. Закрепить существующие workflow по SHA (до включения политики!)

1. Найди все `uses:` в `.github/workflows/*.yml` и `.github/actions/**`.
2. Для каждого стороннего действия (кроме локальных `./...`) определи полный 40-символьный SHA коммита, на который указывает текущий тег:
   `gh api repos/<owner>/<action>/commits/<tag> --jq .sha`
   (для аннотированных тегов проверь, что получен SHA коммита, а не объекта тега).
3. Замени `uses: owner/action@v4` на `uses: owner/action@<40-символьный SHA> # v4.x.y`, сохранив версию комментарием.
4. Для reusable workflows сделай то же самое.
5. В каждый workflow добавь минимальные права на верхнем уровне: `permissions: contents: read`. Если конкретному job нужна запись, выдай её только этому job.
6. Закоммить в ветку `chore/security-hardening` и открой PR. Дождись зелёного CI и смержи, только если у меня есть право мержить. Иначе остановись и сообщи.

## Шаг 2. Политика Actions (Settings → Actions → General)

Используй API:

```bash
# Разрешить только выбранные действия + требовать SHA-пиннинг
gh api -X PUT repos/StarLeG/<REPO>/actions/permissions \
  -F enabled=true -f allowed_actions=selected -F sha_pinning_required=true

# Белый список действий
gh api -X PUT repos/StarLeG/<REPO>/actions/permissions/selected-actions \
  -F github_owned_allowed=false -F verified_allowed=false \
  -f 'patterns_allowed[]=StarLeG/*' \
  -f 'patterns_allowed[]=actions/checkout@*' \
  -f 'patterns_allowed[]=<другие реально используемые действия из шага 1>'

# GITHUB_TOKEN: только чтение, Actions не может одобрять PR
gh api -X PUT repos/StarLeG/<REPO>/actions/permissions/workflow \
  -f default_workflow_permissions=read -F can_approve_pull_request_reviews=false

# Запуск workflow от внешних контрибьюторов только после ручного одобрения
gh api -X PUT repos/StarLeG/<REPO>/actions/permissions/fork-pr-contributor-approval \
  -f approval_policy=all_external_contributors
```

Белый список составь строго по тем действиям, которые реально найдены в workflow на шаге 1 (без лишних wildcard). Если какой-то эндпоинт вернул 404 или 422, не придумывай обходной путь: покажи ответ и скажи, какую настройку нужно включить вручную в UI.

## Шаг 3. Безопасность репозитория (Settings → Code security)

Включи через API (`PATCH repos/StarLeG/<REPO>` с `security_and_analysis`, `PUT .../vulnerability-alerts`, `PUT .../automated-security-fixes`, `PUT .../private-vulnerability-reporting`):
- Dependency graph и Dependabot alerts;
- Dependabot security updates;
- Secret scanning и Push protection;
- Private vulnerability reporting.

## Шаг 4. Защита ветки `main` (Ruleset или Branch protection)

- Изменения только через Pull Request (минимум 0 обязательных ревью, если я единственный мейнтейнер, иначе 1);
- Обязательные status checks: имена job из CI (возьми из последнего успешного запуска);
- Запрет force push и удаления ветки;
- Требовать актуальность ветки перед мержем;
- Правила не обходить, включая администраторов (если это мешает мне работать в одиночку, покажи вариант и спроси).

## Шаг 5. Файлы в PR `chore/security-hardening`

1. `.github/dependabot.yml`: экосистема `github-actions` (еженедельно) плюс экосистемы проекта, если они есть (например, `pip`, `npm`, `cargo`; для CMake/Qt автообновления нет, пропусти). Dependabot сам обновляет SHA-пины.
2. `SECURITY.md`: как сообщить об уязвимости (через Private vulnerability reporting), поддерживаемые версии.
3. `.github/CODEOWNERS`: `* @StarLeG`.
4. Если нет, добавь `LICENSE` и спроси меня, какую лицензию выбрать (не выбирай сам).

## Итог

Выведи:
- таблицу изменённых настроек (было → стало);
- список закреплённых действий (`action → тег → SHA`);
- ссылку на PR;
- список того, что не удалось сделать через API и нужно сделать вручную.