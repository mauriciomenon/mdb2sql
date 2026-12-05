// Schema tab
import type { AppCtx } from './App';
import { nullableText } from './logic';

// the Schema tab: column, type and nullable of the open table
export function SchemaTable({ app }: { app: AppCtx }) {
  const { schema, t } = app;
  return (
    <table className="schema">
      <thead>
        <tr>
          <th className="n" aria-hidden="true" />
          <th scope="col">{t('schema.column')}</th>
          <th scope="col">{t('schema.type')}</th>
          <th scope="col">{t('schema.nullable')}</th>
        </tr>
      </thead>
      <tbody>
        {schema.map((col, i) => (
          <tr key={col.name}>
            <td className="n" aria-hidden="true">{i + 1}</td>
            <td>{col.name}</td>
            <td>{col.type}</td>
            <td>{nullableText(col.null, t)}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}
